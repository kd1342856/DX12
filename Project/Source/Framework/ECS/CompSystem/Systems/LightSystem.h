#pragma once
#include <algorithm>
#include <vector>
#include "../../../../Graphics/Shader/ShaderManager/ShaderManager.h"
#include "../../../../Graphics/Shader/PhotometricUnits.h"
#include "../../../../Graphics/Shadow/LocalShadowManager.h"
#include "../../../Manager/Collision/CollisionManager.h"

// PointLightDataを持つエンティティを毎フレーム集めてShaderManagerへ送るシステム。
// - フリッカー(明滅)はここでCPU側に計算し、送るColorに反映させる(シェーダー側は
//   ただの点光源として扱うだけで済む)。
// - シェーダー側の配列(g_PL[8])には上限があるので、カメラに近い順で上位8個だけを送る。
class LightSystem : public SystemBase
{
public:
    // RenderScene直前に、実際に描画へ使うカメラの位置を渡して呼ぶ想定(近い順のソートに使う)。
    void Update(float deltaTime, const Math::Vector3& viewerPos)
    {
        m_elapsedTime += deltaTime;

        struct Candidate { Math::Vector3 pos; float rangeSq; CBufferData::PointLight data; Entity entity; bool castShadow; };
        std::vector<Candidate> candidates;
        // 前露出: 物理単位の値に露出を掛けてから送る
        const float exposure = ShaderManager::Instance().GetExposure();
        candidates.reserve(m_entities.size());

        for (auto const& entity : m_entities)
        {
            auto& trans = m_pCoordinator->GetComponent<TransformData>(entity);
            auto& light = m_pCoordinator->GetComponent<PointLightData>(entity);
            if (!light.m_enabled) continue;

            Math::Vector3 pos = trans.m_worldMatrix.Translation();

            float intensityMul = 1.0f;
            if (light.m_flickerEnabled)
            {
                // 複数の高さの違う正弦波+ノイズ寄りのjitterを足して、機械的すぎない揺らぎにする。
                float t = (m_elapsedTime + light.m_flickerSeed) * light.m_flickerSpeed;
                float wave = sinf(t) * 0.6f + sinf(t * 2.7f + 1.3f) * 0.4f; // -1..1
                float flicker = 0.5f + 0.5f * wave; // 0..1
                intensityMul = 1.0f - light.m_flickerIntensity * (1.0f - flicker);
                if (intensityMul < 0.0f) intensityMul = 0.0f;
            }

            CBufferData::PointLight pl = {};
            pl.Pos = pos;
            pl.Range = light.m_range;
            // 光束(lm)を光度(cd)に直す。シェーダーで逆二乗を掛けると照度(lx)になる
            const float candela = PhotometricUnits::LumensToCandela(light.m_intensity);
            pl.Color = PhotometricUnits::MakeLightColor(light.m_color, light.m_temperature) * (candela * intensityMul * exposure);

            pl.ShadowCubeIndex = -1.0f;
            pl.SourceRadius = light.m_sourceRadius;
            pl.ShadowBias = 1.0f;

            float distSq = Math::Vector3::DistanceSquared(pos, viewerPos);
            candidates.push_back({ pos, distSq, pl, entity, light.m_castShadow });

            // エディタでの配置確認用ギズモ(常に描画しておいても、実際に画面に出るのは
            // RenderEditorのDebugDraw経由でエディタモードの時だけ)。
            DrawGizmo(pos, light.m_color, light.m_range);
        }

        std::sort(candidates.begin(), candidates.end(),
            [](const Candidate& a, const Candidate& b) { return a.rangeSq < b.rangeSq; });

        constexpr int kMaxPointLights = 8;
        auto& lightData = ShaderManager::Instance().GetMutableLightData();
        int count = (std::min)((int)candidates.size(), kMaxPointLights);
        for (int i = 0; i < count; ++i)
        {
            CBufferData::PointLight& pl = candidates[i].data;
            // 近い順に、空いているキューブの影の枠を割り当てる(LocalShadowManager::BeginFrameの後に呼ばれる前提)
            if (candidates[i].castShadow)
            {
                pl.ShadowCubeIndex = static_cast<float>(LocalShadowManager::Instance().RequestCubeShadow(candidates[i].entity, pl.Pos, pl.Range));
            }
            lightData.PL[i] = pl;
        }
        lightData.PL_Count = count;
    }

private:
    float m_elapsedTime = 0.0f;

    static void DrawGizmo(const Math::Vector3& pos, const Math::Vector3& color, float range)
    {
        ImU32 col = IM_COL32(
            (int)(saturate(color.x) * 255), (int)(saturate(color.y) * 255), (int)(saturate(color.z) * 255), 255);

        // 中心の十字
        const float s = 0.15f;
        auto& cm = CollisionManager::Instance();
        cm.AddDebugLine(pos - Math::Vector3(s, 0, 0), pos + Math::Vector3(s, 0, 0), col);
        cm.AddDebugLine(pos - Math::Vector3(0, s, 0), pos + Math::Vector3(0, s, 0), col);
        cm.AddDebugLine(pos - Math::Vector3(0, 0, s), pos + Math::Vector3(0, 0, s), col);

        // Range(減衰距離)を示す水平の円(XZ平面、簡易12角形)
        constexpr int kSegments = 12;
        for (int i = 0; i < kSegments; ++i)
        {
            float a0 = (float)i / kSegments * 6.28318530718f;
            float a1 = (float)(i + 1) / kSegments * 6.28318530718f;
            Math::Vector3 p0 = pos + Math::Vector3(cosf(a0), 0, sinf(a0)) * range;
            Math::Vector3 p1 = pos + Math::Vector3(cosf(a1), 0, sinf(a1)) * range;
            cm.AddDebugLine(p0, p1, col);
        }
    }

    static float saturate(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
};

// SpotLightDataを持つエンティティを毎フレーム集めてShaderManagerへ送るシステム。
// シェーダー側の配列(g_SL[10])に上限があるので、カメラに近い順で上位10個だけを送る。
class SpotLightSystem : public SystemBase
{
public:
    void Update(const Math::Vector3& viewerPos)
    {
        struct Candidate { float distSq; CBufferData::SpotLight data; Entity entity; bool castShadow; float outerRadians; };
        // 毎フレーム確保しないよう、配列を使い回す(メインスレッドからしか呼ばない)
        static std::vector<Candidate> s_candidates;
        std::vector<Candidate>& candidates = s_candidates;
        candidates.clear();
        // 前露出: 物理単位の値に露出を掛けてから送る
        const float exposure = ShaderManager::Instance().GetExposure();
        candidates.reserve(m_entities.size());

        for (auto const& entity : m_entities)
        {
            auto& trans = m_pCoordinator->GetComponent<TransformData>(entity);
            auto& light = m_pCoordinator->GetComponent<SpotLightData>(entity);

            // 同じエンティティにモデルがあれば、点灯中だけモデル自体を発光させる(Bloomで光って見える)
            if (auto* pModel = m_pCoordinator->TryGetComponent<ModelRenderData>(entity))
            {
                // 発光の輝度(nit)。露出はシェーダーで掛ける
                pModel->m_glowColor = (light.m_enabled && !light.m_flickerOff)
                    ? PhotometricUnits::MakeLightColor(light.m_color, light.m_temperature) * light.m_modelGlow
                    : Math::Vector3::Zero;
                pModel->m_glowMaterial = light.m_glowMaterial;
                pModel->m_glowReflectMaterial = light.m_glowReflectMaterial;
                pModel->m_glowReflectScale = light.m_glowReflectScale;
            }

            if (!light.m_enabled || light.m_flickerOff) continue;

            Math::Vector3 pos = Math::Vector3::Transform(light.m_localOffset, trans.m_worldMatrix);
            Math::Vector3 dir = Math::Vector3::TransformNormal(light.m_localDirection, trans.m_worldMatrix);
            if (dir.LengthSquared() < 1e-8f) continue;
            dir.Normalize();

            // シェーダーは角度ではなくcosで比較する(InnerCorn > OuterCornである必要がある)
            float outerDeg = (std::max)(light.m_outerAngle, 0.1f);
            float innerDeg = (std::min)(light.m_innerAngle, outerDeg - 0.05f);
            const float kDegToRad = 3.14159265f / 180.0f;

            CBufferData::SpotLight sl = {};
            sl.Pos = pos;
            sl.Dir = dir;
            sl.Range = light.m_range;
            // 光度(cd)。シェーダーで逆二乗を掛けると照度(lx)になる
            sl.Color = PhotometricUnits::MakeLightColor(light.m_color, light.m_temperature) * (light.m_intensity * exposure);
            sl.InnerCorn = cosf(innerDeg * kDegToRad);
            sl.OuterCorn = cosf(outerDeg * kDegToRad);
            sl.ShadowIndex = -1.0f;
            sl.ShadowCubeIndex = -1.0f;
            sl.ShadowBias = 1.0f;
            sl.SourceRadius = light.m_sourceRadius;
            sl.mLightVP = Math::Matrix::Identity;

            candidates.push_back({ Math::Vector3::DistanceSquared(pos, viewerPos), sl, entity, light.m_castShadow, outerDeg * kDegToRad });

            DrawGizmo(pos, dir, light.m_range, outerDeg * kDegToRad, light.m_color);
        }

        std::sort(candidates.begin(), candidates.end(),
            [](const Candidate& a, const Candidate& b) { return a.distSq < b.distSq; });

        constexpr int kMaxSpotLights = 10;
        auto& lightData = ShaderManager::Instance().GetMutableLightData();
        int count = (std::min)((int)candidates.size(), kMaxSpotLights);
        for (int i = 0; i < count; ++i)
        {
            CBufferData::SpotLight& sl = candidates[i].data;
            // 近い順に影の枠を割り当てる。狭いスポットは2D配列、広いスポットは解像度が足りないのでキューブ配列
            if (candidates[i].castShadow)
            {
                auto& shadowManager = LocalShadowManager::Instance();
                if (candidates[i].outerRadians <= LocalShadowManager::kMaxSpotShadowOuterAngle * (3.14159265f / 180.0f))
                {
                    sl.ShadowIndex = static_cast<float>(shadowManager.RequestSpotShadow(candidates[i].entity, sl.Pos, sl.Dir, candidates[i].outerRadians, sl.Range, sl.mLightVP));
                }
                else
                {
                    sl.ShadowCubeIndex = static_cast<float>(shadowManager.RequestCubeShadow(candidates[i].entity, sl.Pos, sl.Range));
                }
            }
            lightData.SL[i] = sl;
        }
        lightData.SL_Count = count;
    }

private:
    // 光源位置から照射方向への線と、Range先の円錐の縁(4本)を描く
    static void DrawGizmo(const Math::Vector3& pos, const Math::Vector3& dir, float range, float outerRad, const Math::Vector3& color)
    {
        auto sat = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };
        ImU32 col = IM_COL32((int)(sat(color.x) * 255), (int)(sat(color.y) * 255), (int)(sat(color.z) * 255), 255);
        auto& cm = CollisionManager::Instance();

        Math::Vector3 up = (fabsf(dir.y) < 0.99f) ? Math::Vector3(0, 1, 0) : Math::Vector3(1, 0, 0);
        Math::Vector3 side = dir.Cross(up);
        side.Normalize();
        Math::Vector3 up2 = side.Cross(dir);

        Math::Vector3 tip = pos + dir * range;
        float radius = tanf((std::min)(outerRad, 1.5f)) * range;
        cm.AddDebugLine(pos, tip, col);
        cm.AddDebugLine(pos, tip + side * radius, col);
        cm.AddDebugLine(pos, tip - side * radius, col);
        cm.AddDebugLine(pos, tip + up2 * radius, col);
        cm.AddDebugLine(pos, tip - up2 * radius, col);
    }
};
