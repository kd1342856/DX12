#include "../../Pch.h"
#include "GameManager.h"
#include "../../Graphics/Shader/ShaderLibrary.h"
#include "../../Graphics/Shader/LitShader/LitShader.h"
#include "../../Graphics/Shader/ShadowShader/ShadowShader.h"
#include "../../Graphics/Shader/SkinningShader/SkinningShader.h"
#include "../../Graphics/Shader/PostProcessShader/PostProcessShader.h"
#include "../../Graphics/Shader/BloomShader/BloomShader.h"
#include "../../Graphics/Shader/GodRaysShader/GodRaysShader.h"
#include "../../Graphics/Shader/NormalPrepassShader/NormalPrepassShader.h"
#include "../../Graphics/Shader/SSAOShader/SSAOShader.h"
#include "../../Graphics/Shader/SSROpaqueShader/SSROpaqueShader.h"
#include "../../Graphics/Shader/SkyShader/SkyShader.h"
#include "../../Graphics/Shader/FogShader/FogShader.h"
#include "../../Graphics/Shader/MistShader/MistShader.h"
#include "../../Graphics/Shader/ParticleShader/ParticleShader.h"
#include "../../Graphics/Shader/HDRCompositeShader/HDRCompositeShader.h"
#include "../../Graphics/Shader/VelocityShader/VelocityShader.h"
#include "../../Graphics/Shader/ComputeShader/ComputeShader.h"
#include "../../Graphics/Renderer/Renderer.h"
#include "../../Graphics/Renderer/MotionVectors.h"
#include "../../Graphics/Renderer/TemporalAA.h"
#include "../../Graphics/Renderer/AutoExposure.h"
#include "../../Graphics/Renderer/MotionBlur.h"
#include "../../Graphics/Renderer/EnvironmentBRDF.h"
#include "../../Graphics/Renderer/ReflectionProbes.h"
#include "../../Graphics/Renderer/RaytracingScene.h"
#include "../../Graphics/Renderer/DDGIVolume.h"
#include "../../Graphics/Renderer/VolumetricFog.h"
#include "../../Graphics/Renderer/PathTracer.h"
#include "Scene/Scene.h"
#include "../Object/GameObject.h"
#include "../ECS/CompSystem/Systems/RenderSystem.h"
#include "../ECS/CompSystem/SpriteRenderSystem/SpriteRenderSystem.h"
#include "../ECS/CompSystem/Systems/TransformSystem.h"
#include "../ECS/CompSystem/Systems/CameraSystem.h"
#include "../ECS/CompSystem/Systems/AnimationSystem.h"
#include "../ECS/CompSystem/Systems/ScriptSystem.h"
#include "../ECS/CompSystem/Systems/LightSystem.h"
#include "../ECS/ComponentSerializerRegistration.h"
#include "../DirectX/Utility/Profiler.h"

// GameManager の static メンバ変数の定義
bool GameManager::s_alive = true;
GameManager& GameManager::Instance()
{
    static GameManager instance;
    return instance;
}

void GameManager::Init()
{
    // アプリ起動時に1回だけ呼ぶ想定。GameScene::Init()等から誤って毎回呼ばれると、
    // ECSCoordinator::Init()がEntity/Component/SystemManagerを丸ごと新しいものに
    // 差し替えてしまい、その時点で生きている全Entity参照(古いシーンのGameObjectや
    // 各種static参照等)が無効になって「存在しないEntity」で落ちる原因になっていた
    // (シーン切り替え時にクラッシュしていた不具合の根本原因)。
    // 二重初期化を防ぐガード。
    if (m_isInitialized) return;
    m_isInitialized = true;

    m_ecs.Init();
    RegisterComponentSerializers();

    // --- Component 型登録 ---
    m_ecs.RegisterComponent<TransformData>();
    m_ecs.RegisterComponent<CameraData>();
    m_ecs.RegisterComponent<ModelRenderData>();
    m_ecs.RegisterComponent<ShaderData>();
    m_ecs.RegisterComponent<AnimationDataComponent>();
    m_ecs.RegisterComponent<ColliderData>();
    m_ecs.RegisterComponent<NativeScriptData>();
    m_ecs.RegisterComponent<SpriteData>();
    m_ecs.RegisterComponent<PointLightData>();
    m_ecs.RegisterComponent<SpotLightData>();

    // --- System 登録 & Signature 設定 ---
    m_spScriptSystem = m_ecs.RegisterSystem<ScriptSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<NativeScriptData>());
        m_ecs.SetSystemSignature<ScriptSystem>(sig);
        m_spScriptSystem->m_pCoordinator = &m_ecs;
    }

    m_spTransformSystem = m_ecs.RegisterSystem<TransformSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        m_ecs.SetSystemSignature<TransformSystem>(sig);
        m_spTransformSystem->m_pCoordinator = &m_ecs;
    }

    m_spCameraSystem = m_ecs.RegisterSystem<CameraSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        sig.set(m_ecs.GetComponentType<CameraData>());
        m_ecs.SetSystemSignature<CameraSystem>(sig);
        m_spCameraSystem->m_pCoordinator = &m_ecs;
    }

    m_spAnimationSystem = m_ecs.RegisterSystem<AnimationSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<AnimationDataComponent>());
        sig.set(m_ecs.GetComponentType<ModelRenderData>());
        m_ecs.SetSystemSignature<AnimationSystem>(sig);
        m_spAnimationSystem->m_pCoordinator = &m_ecs;
    }

    m_spRenderSystem = m_ecs.RegisterSystem<RenderSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        sig.set(m_ecs.GetComponentType<ModelRenderData>());
        m_ecs.SetSystemSignature<RenderSystem>(sig);
        m_spRenderSystem->m_pCoordinator = &m_ecs;
    }

    m_spSpriteRenderSystem = m_ecs.RegisterSystem<SpriteRenderSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        sig.set(m_ecs.GetComponentType<SpriteData>());
        m_ecs.SetSystemSignature<SpriteRenderSystem>(sig);
        m_spSpriteRenderSystem->m_pCoordinator = &m_ecs;
    }

    m_spLightSystem = m_ecs.RegisterSystem<LightSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        sig.set(m_ecs.GetComponentType<PointLightData>());
        m_ecs.SetSystemSignature<LightSystem>(sig);
        m_spLightSystem->m_pCoordinator = &m_ecs;
    }

    m_spSpotLightSystem = m_ecs.RegisterSystem<SpotLightSystem>();
    {
        Signature sig;
        sig.set(m_ecs.GetComponentType<TransformData>());
        sig.set(m_ecs.GetComponentType<SpotLightData>());
        m_ecs.SetSystemSignature<SpotLightSystem>(sig);
        m_spSpotLightSystem->m_pCoordinator = &m_ecs;
    }

    CollisionManager::Instance().Init();
        JobSystem::Instance().Init();

    auto* pDevice = &GDF::Instance().GetGraphicsDevice();
    // シェーダーモデル6.6(バインドレス)に対応しているか。描画のシェーダーのルートシグネチャと、
    // LitShader・SkinningShaderのピクセルシェーダーの版(レイトレースの影と反射)に使うので、先に調べる
    ComputeShader::InitializeShared(pDevice->GetDevice());
    ShaderLibrary::Instance().Register<LitShader>(pDevice);
    ShaderLibrary::Instance().Register<ShadowShader>(pDevice);
    ShaderLibrary::Instance().Register<SkinningShader>(pDevice);
    ShaderLibrary::Instance().Register<PostProcessShader>(pDevice);
    ShaderLibrary::Instance().Register<BloomShader>(pDevice);
    ShaderLibrary::Instance().Register<GodRaysShader>(pDevice);
    ShaderLibrary::Instance().Register<NormalPrepassShader>(pDevice);
    ShaderLibrary::Instance().Register<SSAOShader>(pDevice);
    ShaderLibrary::Instance().Register<SSROpaqueShader>(pDevice);
    ShaderLibrary::Instance().Register<SkyShader>(pDevice);
    ShaderLibrary::Instance().Register<FogShader>(pDevice);
    ShaderLibrary::Instance().Register<MistShader>(pDevice);
    ShaderLibrary::Instance().Register<ParticleShader>(pDevice);
    ShaderLibrary::Instance().Register<VelocityShader>(pDevice);
    ShaderLibrary::Instance().Register<HDRCompositeShader>(pDevice);

    // バインドレスのコンピュートを使う速度・TAAなど。描画解像度で作る
    MotionVectors::Instance().Initialize(Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
    TemporalAA::Instance().Initialize(Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
    AutoExposure::Instance().Initialize();
    MotionBlur::Instance().Initialize(Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
    EnvironmentBRDF::Instance().Initialize();
    ReflectionProbes::Instance().Initialize();
    // レイトレース(DXR 1.1)とDDGI
    RaytracingScene::Instance().Initialize();
    DDGIVolume::Instance().Initialize();
    VolumetricFog::Instance().Initialize(Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
    PathTracer::Instance().Initialize(Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
}

void GameManager::Update(float deltaTime, class Scene* pScene)
{
    GetECS().FlushCommands();

    if (!pScene) return;

    {
        // Player/Ghost等のスクリプトロジック - GhostAIの経路探索(NavMeshクエリ)も含む。
        PROFILE_CPU_SCOPE("ScriptSystem::Update");
        m_spScriptSystem->Update(deltaTime);
    }

    {
        PROFILE_CPU_SCOPE("AnimationSystem::Update");
        m_spAnimationSystem->Update(deltaTime);
    }

    // Transform: ルートオブジェクトから階層更新
    // 配列は使い回す(毎フレーム確保しない)。中身はこの関数の最後で手放す
    std::vector<std::shared_ptr<class GameObject>>& roots = m_rootObjects;
    roots.clear();
    for (auto& obj : pScene->GetGameObjects()) {
        if (!obj->GetParent()) roots.push_back(obj);
    }
    {
        PROFILE_CPU_SCOPE("TransformSystem::Update");
        m_spTransformSystem->Update(roots);
    }

    // Collision
    {
        PROFILE_CPU_SCOPE("CollisionManager::Solve");
        CollisionManager::Instance().SetScene(pScene);
        CollisionManager::Instance().ClearDebugLines();
        CollisionManager::Instance().Solve(pScene);
    }

    // 衝突後の Transform 再更新
    {
        PROFILE_CPU_SCOPE("TransformSystem::Update");
        m_spTransformSystem->Update(roots);
    }

    {
        PROFILE_CPU_SCOPE("CameraSystem::Update");
        m_spCameraSystem->Update(deltaTime);
    }
    {
        PROFILE_CPU_SCOPE("ScriptSystem::PostUpdate");
        m_spScriptSystem->PostUpdate();
    }

    // 消されたオブジェクトが次のフレームまで残らないよう、参照だけ手放す(領域は残る)
    roots.clear();

    GetECS().FlushCommands();
}

void GameManager::Shutdown()
{
    if (!s_alive) return;
    s_alive = false;
    
    // 全エンティティとコンポーネントを安全に破棄
    m_ecs.Shutdown();
    
    JobSystem::Instance().Shutdown();
}


