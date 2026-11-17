#pragma once

// PointLightDataを持つエンティティを毎フレーム集めてShaderManagerへ送るシステム。
// - フリッカー(明滅)はここでCPU側に計算し、送るColorに反映させる(シェーダー側は
//   ただの点光源として扱うだけで済む)。
// - シェーダー側の配列(g_PL[8])には上限があるので、カメラに近い順で上位8個だけを送る。
class LightSystem : public SystemBase
{
public:
    // RenderScene直前に、実際に描画へ使うカメラの位置を渡して呼ぶ想定(近い順のソートに使う)。
    void Update(float deltaTime, const Math::Vector3& viewerPos);

private:
    float m_elapsedTime = 0.0f;

    static void DrawGizmo(const Math::Vector3& pos, const Math::Vector3& color, float range);

    static float saturate(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
};

// SpotLightDataを持つエンティティを毎フレーム集めてShaderManagerへ送るシステム。
// シェーダー側の配列(g_SL[10])に上限があるので、カメラに近い順で上位10個だけを送る。
class SpotLightSystem : public SystemBase
{
public:
    void Update(const Math::Vector3& viewerPos);

private:
    // 光源位置から照射方向への線と、Range先の円錐の縁(4本)を描く
    static void DrawGizmo(const Math::Vector3& pos, const Math::Vector3& dir, float range, float outerRad, const Math::Vector3& color);
};
