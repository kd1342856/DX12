#pragma once

// RenderSystem: Draws entities with Transform + ModelRenderData components
class RenderSystem : public SystemBase
{
public:
	Math::Vector3 GetLightDirection() const { return m_lightDirection; }
	void SetLightDirection(const Math::Vector3& dir) { m_lightDirection = dir; }

	Entity GetCameraEntity() const { return m_cameraEntity; }
	void SetCameraEntity(Entity cameraEntity) { m_cameraEntity = cameraEntity; }

	// TAAのジッター(投影のずれ、NDC)。深度プリパス・メインの描画・速度のパスの投影に足す。
	// メインのカメラの描画の間だけ設定し、終わったら0に戻す(反射やプレビューには掛けない)
	void SetProjectionJitter(const Math::Vector2& jitterNdc) { m_projectionJitter = jitterNdc; }

	// RendererPanel用の実行時トグル - 描画の不具合がカリング（フラスタム/ポータルルーム）に
	// 起因するのか、それとは無関係なのかをA/Bテストするためにオフにする。
	static inline bool s_enableFrustumCulling = true;
	static inline bool s_enableRoomCulling = true;

	// ModelRenderData.m_glowColorが設定されていれば(照明の点灯中など)、Emissiveを上書きした
	// マテリアルのコピーをscratchに作って返す。共有マテリアル自体は書き換えない
	// (同じモデルを使う消灯中の照明まで光ってしまうため)。対象外ならそのまま返す。
	static const Material& ResolveGlowMaterial(const ModelRenderData& model, const Material& mat, Material& scratch);

	void RenderShadow();

	// 局所光源(スポットライト・点光源)の影。LocalShadowManagerが割り当てた枠のうち、
	// 中身が古いもの(ライトが動いた・範囲内で影を落とす物が動いた・まだ描いていない)だけを描き直す。
	// 動かないライトの影はこれでキャッシュされ、範囲内で何も動かなければ描かない
	void RenderLocalLightShadows();

	// 最大3枚(3窓)まで同時にアクティブな平面反射をサポートする。各アクティブな
	// ReflectionComponentに専用の反射カメラ+RT(スロット0〜2)を割り当て、そのメッシュの
	// Material.reflectionSlotにスロット番号を書き込む。ガラスのピクセルシェーダーは
	// 自分のreflectionSlotに対応するg_planarReflectionMapN/g_mReflectionVP[N]を使う。
	// 4枚目以降が同時にアクティブになった場合は割り当てられず(見つかった順の先着3枚まで)、
	// SSRフォールバックのまま表示される - 既知の制限。
	void RenderReflection(Entity cameraEntity);

	// SSAO/SSR用のビュー空間法線プリパス。RenderScene直前に呼ぶ。
	// スキニングメッシュ/半透明/Skyは対象外(近似用途のため単純化 - Phase3の既知の制限)。
	// 深度プリパス。シーンの深度(pDepthRTの深度)と、SSAO・SSR用のビュー空間の法線(pNormalRT)を描く。
	// メインの描画(RenderSceneのuseDepthPrepass)は、ここで描いたメッシュをEQUALで描くので、
	// 見えているピクセルだけに重いライティングが走る。描く条件はLitShader::IsDepthPrepassMaterialと合わせること
	void RenderNormalPrepass(Entity cameraEntity, class RenderTarget* pNormalRT, class RenderTarget* pDepthRT);

	// useDepthPrepass: 直前にRenderNormalPrepassでpRTの深度を描いたならtrue。プリパスで描いた不透明のメッシュをEQUALで描く
	void RenderScene(Entity cameraEntity, class RenderTarget* pRT = nullptr, bool useDepthPrepass = false);

	// シーンを描く視点と、描き方
	struct SceneView
	{
		Math::Matrix view;
		Math::Matrix projection;        // 描画に使う投影(ジッターを含んでよい)
		Math::Matrix cullingProjection; // カリングに使う投影(ジッターを含まない)
		bool useDepthPrepass = false;
		// 反射プローブの撮影。ルームカリング・半透明・パーティクル・屈折用のコピーを省く
		// (半透明とガラスは、メインの視点の画面のテクスチャ(深度・屈折・SSR)を読むため正しく描けない)
		bool isProbeCapture = false;
	};

	// 行列を指定してシーンを描く(メインのカメラ・プレビュー・反射プローブの撮影で共通)
	void RenderSceneView(const SceneView& sceneView, class RenderTarget* pRT);

	// レイトレース(DDGI・パストレーサー・レイトレースの影と反射)の加速構造に、不透明とアルファテストのメッシュを並べる。
	// スキニングのモデルは骨で変形した形で入れる。影を落とさない物(プレイヤーの体・手に持つ物)は、
	// 光をさえぎらないよう入れない。照明の点灯(m_glowColor)による発光も、当たった所の明るさとして入れる
	void BuildRaytracingScene();

	// 速度(モーションベクトル)を描く。メインの描画(RenderScene)の後に呼ぶ。
	// カメラの動きによる速度を全画面に書いてから、前のフレームから動いた物だけを描き直して上書きする
	void RenderVelocity(Entity cameraEntity, class RenderTarget* pSceneRT);

private:
	// 影の1面(2D配列の1枚、またはキューブの1面)を描く
	void RenderShadowFace(ShadowMapArray* pShadowMaps, UINT faceIndex, const Math::Matrix& view, const Math::Matrix& projection);

	// 影を落とす物を、今のcontextのView/Projectionで深度だけ描く
	void DrawShadowCasters(const DirectX::BoundingFrustum& frustum);

	static bool IsShadowCaster(const ModelRenderData& model);

	// 影を落とす物のうち、前のフレームから動いた(または現れた・消えた)物の範囲を集める。
	// 局所光源の影の枠は、この範囲がライトの届く範囲に重なったときだけ描き直す
	void UpdateShadowCasterChanges();

	bool IsShadowCasterChangedNear(const Math::Vector3& lightPosition, float range) const;

	struct ShadowCasterState
	{
		uint64_t signature = 0;
		DirectX::BoundingSphere bounds;
		uint64_t lastSeenFrame = 0;
	};
	std::unordered_map<Entity, ShadowCasterState> m_shadowCasterStates;
	std::vector<DirectX::BoundingSphere> m_changedShadowCasterBounds;
	uint64_t m_shadowCasterFrame = 0;

	// 速度のパス: 物ごとの前のフレームの位置
	struct MotionState
	{
		Math::Matrix world;
		std::vector<Math::Matrix> nodeDeltas; // スタティックメッシュのノードのアニメーション(扉の開閉など)
		std::vector<Math::Matrix> bones;      // スキニングの骨
		uint64_t lastSeenFrame = 0;
	};
	static bool IsSameMatrices(const Math::Matrix* pA, const Math::Matrix* pB, size_t count);
	std::unordered_map<Entity, MotionState> m_motionStates;
	MotionState m_scratchMotionState;
	uint64_t m_motionFrame = 0;
	Math::Vector2 m_projectionJitter = Math::Vector2::Zero;

	Entity m_cameraEntity = INVALID_ENTITY;
	Math::Vector3 m_lightDirection = Math::Vector3(0.5f, -1.0f, 0.5f);
	// デバッグ: 1フレーム目のみログを出力するためのカウンタ
	int m_debugLogFrameCount = 0;
};

