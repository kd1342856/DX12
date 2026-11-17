#include "HidingSpot.h"
#include "../../../../Framework/Manager/Animation/AnimationManager.h"
#include "../../../../Framework/Manager/Animation/OpenableAnim.h"
#include "../../../../Framework/Manager/Audio/AudioManager.h"

namespace HidingSpot
{
    std::vector<NamedAABB> LoadNodeAABBsFromGltf(const std::string& path, const std::vector<std::string>& suffixes)
    {
        std::vector<NamedAABB> result;
        std::ifstream file(path);
        if (!file) return result;
        nlohmann::json gltf = nlohmann::json::parse(file, nullptr, false);
        if (gltf.is_discarded() || !gltf.contains("nodes")) return result;

        const auto& nodes = gltf["nodes"];
        std::vector<int> parent(nodes.size(), -1);
        for (int i = 0; i < (int)nodes.size(); ++i)
        {
            if (!nodes[i].contains("children")) continue;
            for (int c : nodes[i]["children"]) if (c >= 0 && c < (int)nodes.size()) parent[c] = i;
        }

        auto localMatrix = [&](const nlohmann::json& n) {
            if (n.contains("matrix"))
            {
                // glTFは列優先(列ベクトル用)。そのまま行優先で読むと行ベクトル用(DirectX)の行列になる
                Math::Matrix m;
                float* p = &m._11;
                for (int k = 0; k < 16; ++k) p[k] = n["matrix"][k].get<float>();
                return m;
            }
            Math::Vector3 t(0, 0, 0), sc(1, 1, 1);
            Math::Quaternion q(0, 0, 0, 1);
            if (n.contains("translation")) t = Math::Vector3(n["translation"][0], n["translation"][1], n["translation"][2]);
            if (n.contains("scale"))       sc = Math::Vector3(n["scale"][0], n["scale"][1], n["scale"][2]);
            if (n.contains("rotation"))    q = Math::Quaternion(n["rotation"][0], n["rotation"][1], n["rotation"][2], n["rotation"][3]);
            return Math::Matrix::CreateScale(sc) * Math::Matrix::CreateFromQuaternion(q) * Math::Matrix::CreateTranslation(t);
        };

        for (int i = 0; i < (int)nodes.size(); ++i)
        {
            const std::string name = nodes[i].value("name", "");
            bool match = false;
            for (const auto& sfx : suffixes) if (OpenableAnim::EndsWith(name, sfx.c_str())) { match = true; break; }
            if (!match || !nodes[i].contains("mesh")) continue;

            Math::Matrix world = localMatrix(nodes[i]);
            for (int p = parent[i]; p >= 0; p = parent[p]) world = world * localMatrix(nodes[p]);

            bool any = false;
            Math::Vector3 mn, mx;
            const auto& mesh = gltf["meshes"][nodes[i]["mesh"].get<int>()];
            for (const auto& prim : mesh["primitives"])
            {
                if (!prim.contains("attributes") || !prim["attributes"].contains("POSITION")) continue;
                const auto& acc = gltf["accessors"][prim["attributes"]["POSITION"].get<int>()];
                if (!acc.contains("min") || !acc.contains("max")) continue;
                DirectX::BoundingBox local;
                Math::Vector3 lo(acc["min"][0], acc["min"][1], acc["min"][2]);
                Math::Vector3 hi(acc["max"][0], acc["max"][1], acc["max"][2]);
                DirectX::BoundingBox::CreateFromPoints(local, lo, hi);
                DirectX::BoundingBox box;
                local.Transform(box, world);
                Math::Vector3 c(box.Center), e(box.Extents);
                if (!any) { mn = c - e; mx = c + e; any = true; }
                else { mn = Math::Vector3::Min(mn, c - e); mx = Math::Vector3::Max(mx, c + e); }
            }
            if (!any) continue;
            // 右手系 -> 左手系(Z反転)
            float zMin = -mx.z, zMax = -mn.z;
            mn.z = zMin; mx.z = zMax;
            result.push_back({ name, mn, mx });
        }
        return result;
    }

    void TransformAABB(const Math::Vector3& mn, const Math::Vector3& mx, const Math::Matrix& world, Math::Vector3& outMin, Math::Vector3& outMax)
    {
        DirectX::BoundingBox local, box;
        DirectX::BoundingBox::CreateFromPoints(local, mn, mx);
        local.Transform(box, world);
        Math::Vector3 c(box.Center), e(box.Extents);
        outMin = c - e;
        outMax = c + e;
    }

    std::vector<Spot>& Spots()
    {
        static std::vector<Spot> s_spots;
        return s_spots;
    }

    void Rebuild()
    {
        auto& ecs = GameManager::Instance().GetECS();
        auto& spots = Spots();
        spots.clear();

        for (Entity entity = 0; entity < MAX_ENTITIES; ++entity)
        {
            auto* pModel = ecs.TryGetComponent<ModelRenderData>(entity);
            auto* pTrans = ecs.TryGetComponent<TransformData>(entity);
            if (!pModel || !pTrans || !pModel->m_spModelData || !pModel->m_spModelData->IsLoaded()) continue;
            const auto& anims = pModel->m_spModelData->GetAnimations();

            // 襖のアニメーションを持つモデルだけglTFを読む(全モデルのファイルを読まないように)
            bool hasFusuma = false;
            for (const auto& a : anims) if (a.name.find("Oshiire") != std::string::npos && a.name.find("Fusuma") != std::string::npos) { hasFusuma = true; break; }
            if (!hasFusuma) continue;

            const auto boxes = LoadNodeAABBsFromGltf(pModel->m_filePath, { "Oshiire_Carcass", "Oshiire_Frame", "_Fusuma_L", "_Fusuma_R" });
            for (const auto& carcass : boxes)
            {
                if (!OpenableAnim::EndsWith(carcass.name, "Oshiire_Carcass")) continue;
                // "Oshiire_" / "W2F_Oshiire_" など、同じ押入れの部品に共通の接頭辞
                const std::string prefix = carcass.name.substr(0, carcass.name.size() - std::string("Carcass").size());

                Spot spot;
                spot.entity = entity;
                spot.modelData = pModel->m_spModelData.get();
                TransformAABB(carcass.min, carcass.max, pTrans->m_worldMatrix, spot.boundsMin, spot.boundsMax);

                for (int i = 0; i < (int)anims.size(); ++i)
                {
                    const std::string& name = anims[i].name;
                    if (OpenableAnim::StartsWith(name, prefix.c_str()) && name.find("Fusuma") != std::string::npos)
                        spot.fusumaAnims.push_back(i);
                }
                if (spot.fusumaAnims.empty()) continue;

                // 襖側(=枠"..Frame"がある側)が正面。ゴーストは正面の少し外に立って襖を開ける
                Math::Vector3 center = (spot.boundsMin + spot.boundsMax) * 0.5f;
                Math::Vector3 front = center;
                for (const auto& frame : boxes)
                {
                    if (frame.name != prefix + "Frame") continue;
                    Math::Vector3 fMin, fMax;
                    TransformAABB(frame.min, frame.max, pTrans->m_worldMatrix, fMin, fMax);
                    front = (fMin + fMax) * 0.5f;
                    break;
                }
                Math::Vector3 out = front - center;
                out.y = 0.0f;
                if (out.LengthSquared() > 0.0001f) out.Normalize();
                else out = Math::Vector3(1, 0, 0);
                spot.outDir = out;
                spot.frontPos = Math::Vector3(front.x, spot.boundsMin.y, front.z) + out * 0.6f;
                // 正面に沿った方向の半分の長さ(押入れの端から少し内側まで)
                Math::Vector3 tangent(-out.z, 0.0f, out.x);
                Math::Vector3 ext = (spot.boundsMax - spot.boundsMin) * 0.5f;
                spot.frontHalfWidth = (std::max)(0.0f, fabsf(tangent.x) * ext.x + fabsf(tangent.z) * ext.z - 0.3f);

                // 各襖の閉まっている時の中心(アニメーション名から"_Open"を除いたものが襖のノード名)
                for (int idx : spot.fusumaAnims)
                {
                    std::string nodeName = anims[idx].name;
                    if (OpenableAnim::EndsWith(nodeName, "_Open")) nodeName.resize(nodeName.size() - 5);
                    Math::Vector3 c = spot.frontPos;
                    for (const auto& b : boxes)
                    {
                        if (b.name != nodeName) continue;
                        Math::Vector3 fMin, fMax;
                        TransformAABB(b.min, b.max, pTrans->m_worldMatrix, fMin, fMax);
                        c = (fMin + fMax) * 0.5f;
                        break;
                    }
                    spot.fusumaCenters.push_back(c);
                }
                spots.push_back(std::move(spot));
            }
        }
    }

    Math::Vector3 GetFrontPosNear(const Spot& spot, const Math::Vector3& pos)
    {
        Math::Vector3 tangent(-spot.outDir.z, 0.0f, spot.outDir.x);
        Math::Vector3 d = pos - spot.frontPos;
        float t = d.x * tangent.x + d.z * tangent.z;
        t = (std::max)(-spot.frontHalfWidth, (std::min)(spot.frontHalfWidth, t));
        return spot.frontPos + tangent * t;
    }

    bool IsCacheValid()
    {
        auto& spots = Spots();
        if (spots.empty()) return false;
        auto& ecs = GameManager::Instance().GetECS();
        for (const auto& s : spots)
        {
            auto* pModel = ecs.TryGetComponent<ModelRenderData>(s.entity);
            if (!pModel || pModel->m_spModelData.get() != s.modelData) return false;
        }
        return true;
    }

    const std::vector<Spot>& GetSpots()
    {
        // 押入れが無いシーンで毎回全エンティティを走査しないよう、空の時の作り直しは間引く
        static int s_retryCounter = 0;
        if (!IsCacheValid())
        {
            if (Spots().empty() && s_retryCounter-- > 0) return Spots();
            Rebuild();
            s_retryCounter = 60;
        }
        return Spots();
    }

    bool IsFusumaClosed(const Spot& spot)
    {
        auto& ecs = GameManager::Instance().GetECS();
        auto* pAnim = ecs.TryGetComponent<AnimationDataComponent>(spot.entity);
        if (!pAnim) return true; // 一度も開けていない
        for (int idx : spot.fusumaAnims)
        {
            auto it = pAnim->multiAnims.find(idx);
            if (it == pAnim->multiAnims.end()) continue;
            if (it->second.IsPlaying || it->second.ProgressTime > 0.0f) return false;
        }
        return true;
    }

    bool IsInside(const Spot& spot, const Math::Vector3& pos)
    {
        const float kMargin = 0.05f;
        return pos.x >= spot.boundsMin.x + kMargin && pos.x <= spot.boundsMax.x - kMargin &&
               pos.z >= spot.boundsMin.z + kMargin && pos.z <= spot.boundsMax.z - kMargin &&
               pos.y >= spot.boundsMin.y - 0.3f && pos.y <= spot.boundsMax.y;
    }

    int FindHiding(const Math::Vector3& pos)
    {
        const auto& spots = GetSpots();
        for (int i = 0; i < (int)spots.size(); ++i)
        {
            if (IsInside(spots[i], pos) && IsFusumaClosed(spots[i])) return i;
        }
        return -1;
    }

    void OpenFusuma(const Spot& spot, float soundVolume, const Math::Vector3* nearPos)
    {
        auto& ecs = GameManager::Instance().GetECS();
        auto* pModel = ecs.TryGetComponent<ModelRenderData>(spot.entity);
        if (!pModel || !pModel->m_spModelData) return;
        if (!ecs.TryGetComponent<AnimationDataComponent>(spot.entity))
            ecs.AddComponent<AnimationDataComponent>(spot.entity, AnimationDataComponent{});
        auto* pAnim = ecs.TryGetComponent<AnimationDataComponent>(spot.entity);
        if (!pAnim) return;

        const auto& anims = pModel->m_spModelData->GetAnimations();
        int onlyIdx = -1;
        if (nearPos && spot.fusumaCenters.size() == spot.fusumaAnims.size())
        {
            float best = FLT_MAX;
            for (size_t k = 0; k < spot.fusumaAnims.size(); ++k)
            {
                Math::Vector3 d = spot.fusumaCenters[k] - *nearPos;
                d.y = 0.0f;
                if (d.LengthSquared() < best) { best = d.LengthSquared(); onlyIdx = spot.fusumaAnims[k]; }
            }
        }
        bool played = false;
        for (int idx : spot.fusumaAnims)
        {
            if (onlyIdx >= 0 && idx != onlyIdx) continue;
            auto& data = pAnim->multiAnims[idx];
            if (data.IsPlaying || data.ProgressTime > 0.0f) continue;
            AnimationManager::Instance().PlayMultiAnimation(spot.entity, idx, false, 1.0f);
            if (!played)
            {
                AudioManager::Instance().PlaySEAt(OpenableAnim::OpenSound(anims[idx].name), spot.frontPos, soundVolume, 15.0f);
                played = true;
            }
        }
        // 開いている間も襖の当たり判定が動くように(Player::TryInteractDoorと同じ)
        auto* pCollider = ecs.TryGetComponent<ColliderData>(spot.entity);
        if (pCollider && pCollider->m_isStatic) pCollider->m_isStatic = false;
    }
}
