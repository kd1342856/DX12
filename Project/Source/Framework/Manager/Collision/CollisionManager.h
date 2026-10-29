#pragma once

class GameObject;
class Scene;
class RenderTarget;

#include "CollisionShape.h"
#include "Octree.h"
#include <map>

struct RaycastHit {
    bool hit = false;
    float distance = 0.0f;
    Math::Vector3 point;
    Math::Vector3 normal;
    Entity hitEntity = INVALID_ENTITY;
    std::weak_ptr<CollisionShape> hitShape;
};

class CollisionManager {
public:

    static CollisionManager& Instance();

    void Init();
    void Shutdown();

    void NotifyDestroy(Entity entity);

    // シーン切り替え時に呼ぶ。静的コライダー用オクトツリーは一度構築したら
    // 二度と作り直されず、破棄済みのシーンが持っていたCollisionShapeへの
    // 生ポインタが残ったままになっていた(古いシーンのエンティティIDが新しいシーンで
    // 再利用されると、登録済み扱いされて再登録されずダングリングポインタのまま
    // 衝突判定に使われてしまい、クラッシュする原因になっていた)。
    // シーンをまたぐ前に必ずこれで静的コライダー関連の状態を全てクリアする。
    void ResetForSceneChange();

    void Solve(Scene* scene);

    // ColliderComponentに対してレイキャスト
    RaycastHit Raycast(const Math::Vector3& origin, const Math::Vector3& direction, float maxDistance = 1000.0f, uint32_t collisionMask = 0xFFFFFFFF);

    // メッシュポリゴンに対して直接レイキャスト（ColliderComponent不要）
    // skipNodeNames: nodes with these names (and everything under them) are ignored - e.g. door leaves
    // in the house model, so a closed door doesn't read as a wall when looking for doorways.
    RaycastHit RaycastAgainstMesh(const Math::Vector3& origin, const Math::Vector3& direction, float maxDistance, const std::string& targetName = "",
                                  const std::unordered_set<std::string>* skipNodeNames = nullptr);

    // 現在のシーンを設定
    void SetScene(Scene* scene) { m_pCurrentScene = scene; }
    Scene* GetCurrentScene() const { return m_pCurrentScene; }

    // デバッグ描画の有効/無効
    void SetDebugWireEnabled(bool enabled) { m_debugWireEnabled = enabled; }
    bool IsDebugWireEnabled() const { return m_debugWireEnabled; }

    // デバッグラインの追加
    void AddDebugLine(const Math::Vector3& start, const Math::Vector3& end, ImU32 color);
    // navmesh visualization etc: bypasses the general debug-wire toggle, gated by its own caller instead
    void AddDebugLineAlways(const Math::Vector3& start, const Math::Vector3& end, ImU32 color);
    void AddDebugPolyAlways(const std::vector<Math::Vector3>& verts, ImU32 color);
    void ClearDebugLines();

    // ImGui ImDrawListを使ったワイヤーフレーム描画
    void DrawDebugWires(float screenX = 0.0f, float screenY = 0.0f, float screenW = 0.0f, float screenH = 0.0f, Entity cameraEntity = INVALID_ENTITY, struct ImDrawList* pDrawList = nullptr);

private:
    struct DebugLine {
        Math::Vector3 start;
        Math::Vector3 end;
        ImU32 color;
    };
    std::vector<DebugLine> m_debugLines;

    struct DebugPoly {
        std::vector<Math::Vector3> verts;
        ImU32 color;
    };
    std::vector<DebugPoly> m_debugPolys;

    Octree m_staticOctree;
    Octree m_dynamicOctree;
    bool m_isStaticOctreeBuilt = false;
    std::set<Entity> m_registeredStaticEntities;
    // Static shape AABB at the time it was put into the octree. Mesh colliders (async-loaded
    // models) can grow after registration, so we re-register when the AABB changes.
    std::map<const CollisionShape*, DirectX::BoundingBox> m_registeredStaticAABBs;

    CollisionManager() {}
    ~CollisionManager() {}

    bool m_debugWireEnabled = true;
    Scene* m_pCurrentScene = nullptr;

    struct CollisionPair {
        Entity a, b;
        bool operator<(const CollisionPair& o) const { if (a != o.a) return a < o.a; return b < o.b; }
        bool operator==(const CollisionPair& other) const
        {
            return a == other.a && b == other.b;
        }
    };
    // 前のフレームと今のフレームの衝突の組。毎フレーム確保しないよう、配列を使い回して入れ替える
    // (組の数は少ないので線形に探す)
    std::vector<CollisionPair> m_prevCollisionPairs;
    std::vector<CollisionPair> m_currentCollisionPairs;
    // Solve の作業用。clear で使い回す
    std::vector<Entity> m_dynamicEntities;
    std::vector<Entity> m_allEntities;
    std::vector<OctreeItem> m_potentialCollisions;
};

