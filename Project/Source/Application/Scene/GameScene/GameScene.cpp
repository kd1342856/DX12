#include "../../../Pch.h"
#include "GameScene.h"
#include "PropLayout.h"
#include "../../Benchmark/BenchmarkRunner.h"
#include "../../../Framework/Manager/GameManager.h"
#include "../../../Framework/ECS/CompSystem/SpriteRenderSystem/SpriteRenderSystem.h"
#include "../../../Framework/ECS/CompSystem/Systems/TransformSystem.h"
#include "../../../Framework/ECS/CompSystem/Systems/CameraSystem.h"
#include "../../../Framework/ECS/CompSystem/Systems/AnimationSystem.h"
#include "../../Object/Script/Player/Player.h"
#include "../../../Framework/Manager/Collision/CollisionManager.h"
#include "../../../Framework/Manager/NavMesh/NavMeshManager.h"
#include "../../Object/Script/System/GameSequence.h"
#include "../../Object/Script/Ghost/GhostAI.h"
#include "../../Object/Script/System/RoomArea.h"
#include "../../../Framework/System/JobSystem/JobSystem.h"
#include "../../../Framework/ImGuiEditor/Editor/Editor.h"
#include "../../../Framework/ECS/CompSystem/Systems/ScriptSystem.h"
#include "../../../Graphics/Renderer/Renderer.h"
#include "../../../Graphics/Shader/ShaderManager/ShaderManager.h"
#include "../../../Graphics/Shader/ShaderLibrary.h"
#include "../../../Graphics/Shader/PostProcessShader/PostProcessShader.h"
#include "../../../Graphics/Shader/BloomShader/BloomShader.h"
#include "../../../Graphics/Shader/GodRaysShader/GodRaysShader.h"
#include "../../../Graphics/Shader/SSAOShader/SSAOShader.h"
#include "../../../Graphics/Shader/SSROpaqueShader/SSROpaqueShader.h"
#include "../../../Framework/DirectX/Utility/Profiler.h"
#include "../../../Framework/ECS/CompSystem/Systems/LightSystem.h"
#include "../../../Graphics/Shadow/LocalShadowManager.h"
#include "../../../Graphics/Renderer/MotionVectors.h"
#include "../../../Graphics/Renderer/TemporalAA.h"
#include "../../../Graphics/Renderer/AutoExposure.h"
#include "../../../Graphics/Renderer/PixelProbe.h"
#include "../../../Graphics/Renderer/ReferenceCompare.h"
#include "../../../Graphics/Renderer/BufferViewer.h"
#include "../../../Graphics/Renderer/MaterialPreview.h"
#include "../../../Graphics/Renderer/ShadowViewer.h"
#include "../../../Graphics/Renderer/ProbeViewer.h"
#include "../../../Graphics/Renderer/MotionBlur.h"
#include "../../../Graphics/Renderer/ReflectionProbes.h"
#include "../../../Graphics/Renderer/RaytracingScene.h"
#include "../../../Graphics/Renderer/DDGIVolume.h"
#include "../../../Graphics/Renderer/VolumetricFog.h"
#include "../../../Graphics/Renderer/PathTracer.h"
#include "../../../Graphics/Renderer/QualitySettings.h"
#include "../../../Framework/Manager/Particle/ParticleManager.h"
#include "../../../Framework/Manager/Audio/AudioManager.h"
#include "../../UI/OptionMenu.h"
#include <algorithm>

void GameScene::Init()
{
    // 前のプレイで出ていたパーティクルが残らないようにする
    ParticleManager::Instance().Clear();

    auto pDevice = GraphicsDevice::Instance().GetDevice();

    // GameManager::Init()はApplication::Execute()の起動時に1回だけ呼ぶ想定。
    // (ここで再度呼ぶとECSが全て新しく作り直されてしまい、既存の全EntityIDが無効になってしまうため
    //  ここでは呼ばない。万一呼ばれた場合に備えてGameManager::Init()側にガードを入れてあるが、
    //  ここではEditorの初期化のみ行う)。
    Editor::Init();
    Editor::SetScenePath("Asset/Data/Scene/GameScene.json");

    // Editor::Init()はEditor::s_sceneに新しいSceneオブジェクトを代入する。
    // このタイミングで「前のシーン」が保持していたGameObject群のshared_ptrの参照カウントが
    // 0になって破棄されるため、GameObjectのデストラクタがECSコマンドバッファに
    // DestroyEntityを積むが、それはまだ反映されていない。
    // このままDeserialize()/Scene::Init()(Awake/Start)で新しいシーンを構築した時点で、
    // その破棄コマンドが反映されていないと「前のシーンのまま残っているコンポーネント」が
    // 新シーン側のコードから参照され、既に破棄されたオブジェクトを指すポインタ経由で
    // クラッシュする(SceneManager側でもFlushしているが、初回のEditor::s_scene生成は
    // SceneManagerを経由しないタイミングのため、ここで明示的に反映しておく)。
    GameManager::Instance().GetECS().FlushCommands();

    std::ifstream in("Asset/Data/Scene/GameScene.json");
    if (in.is_open())
    {
        nlohmann::json j;
        in >> j;
        Editor::GetScene()->Deserialize(j);
        Logger::Instance().AddLog(Logger::LogLevel::Info, "Scene Loaded");

        // TEST SERIALIZATION OF SHAPES
        nlohmann::json testOut;
        Editor::GetScene()->Serialize(testOut);
        std::ofstream outTest("Asset/Data/Scene/TestSerialize.json");
        outTest << std::setw(4) << testOut << std::endl;
        Logger::Instance().AddLog(Logger::LogLevel::Info, "TestSerialize.json Written");
    }
    else
    {
        {
            auto cameraObj = Editor::GetScene()->CreateGameObject("MainCamera");
            auto& camTrans = cameraObj->GetComponent<TransformData>();
            camTrans.m_position = Math::Vector3(0, 0, -5.0f);
            cameraObj->AddComponent<CameraData>(CameraData{});
        }
    }

    // 家の小物(layout.json)をランタイム生成する。シーンJSONには含めない(layout.jsonが配置の正)
    const auto props = PropLayout::Spawn(*Editor::GetScene());

    Editor::GetScene()->Init(); // シーンをロードした後、全スクリプトのAwake/Startを呼ぶ
    JobSystem::Instance().Wait();

    // モデルの読み込み(JobSystem)が終わってからでないとアニメーション一覧が無いので、ここで反映する
    PropLayout::ApplyInitialOpen(props);

    // 小物をヒエラルキー上で置いてある部屋(RoomArea)ごとのフォルダに分ける。どの部屋にも無い物はOutside
    {
        auto& ecs = GameManager::Instance().GetECS();
        std::vector<std::pair<std::string, RoomArea*>> rooms;
        for (auto& obj : Editor::GetScene()->GetGameObjects()) {
            if (auto* pScriptData = ecs.TryGetComponent<NativeScriptData>(obj->GetEntityID())) {
                if (auto* room = dynamic_cast<RoomArea*>(pScriptData->Instance.get())) rooms.emplace_back(obj->GetName(), room);
            }
        }
        for (const auto& prop : props) {
            if (!prop.obj) continue;
            const Math::Vector3 pos = prop.obj->GetComponent<TransformData>().m_position;
            std::string roomName = "Outside";
            for (const auto& [name, room] : rooms) {
                if (room->IsInside(pos)) { roomName = name; break; }
            }
            Editor::SetObjectFolder(prop.obj.get(), "World/Props/" + roomName);
        }
    }

    // m_fullscreenGameがtrueでゲームを開始した場合、HandleModeSwitch()のF5トリガを通らないため
    // マウスモードがAbsoluteのままになる。PlayerはFPS視点で操作を開始するため、
    // ここでRelativeモードをセットしておく
    if (m_fullscreenGame) {
        Input::Instance().SetMouseModeRelative();
    }
}

void GameScene::HandleModeSwitch()
{
    if (Input::Instance().IsKeyTrigger(DirectX::Keyboard::Keys::F5)) {
        m_fullscreenGame = !m_fullscreenGame;
        if (m_fullscreenGame) {
            Input::Instance().SetMouseModeRelative();
        } else {
            Input::Instance().SetMouseModeAbsolute();
            m_isCameraDragging = false;
        }
    }
}

void GameScene::Update(float deltaTime)
{
    // ベンチマーク中は、ゲームを止めて決まった経路でカメラだけを動かす
    if (BenchmarkRunner::Instance().IsActive())
    {
        UpdateBenchmark(deltaTime);
        return;
    }

    // オプション画面を開いている間はゲームを止め、描画だけ続ける(背景のゲーム画面で明るさを確認できるように)
    if (UpdateOptionMenu())
    {
        TryBuildNavMesh();
        Render();
        return;
    }

    HandleModeSwitch();

    if (!Editor::GetEditorMode() || m_fullscreenGame)
    {
        UpdateInput();
    }

    UpdateCamera();
    // エディターの自由カメラ中(F5)は、ゲームのスクリプトに入力を渡さない(プレイヤーが一緒に動かないように)。
    // 自由カメラの操作はこの前のUpdateCameraで読んでいる
    Input::Instance().SetGameInputBlocked(Editor::GetEditorMode() && !m_fullscreenGame);
    GameManager::Instance().Update(deltaTime, Editor::GetScene().get());
    Input::Instance().SetGameInputBlocked(false);
    ParticleManager::Instance().Update(deltaTime);
    // NavMeshはGameManager::Updateの後で作る。部屋同士のつながり(開口部)を家のモデルへのレイキャストで
    // 決めるが、CollisionManagerの対象シーン(SetScene)とTransformのワールド行列はGameManager::Updateの
    // 中で確定するため。前に置いていた頃は、家のモデルが読み込み済みだと最初のフレームでシーン未設定の
    // まま作ってしまい、レイが何にも当たらず全ての壁が「開いている」扱いになっていた。
    TryBuildNavMesh();

    Render();
}

void GameScene::Unload()
{
    // オプション画面を開いたままシーンが切り替わった時(フェード中に開いた等)に、音が止まったままにならないようにする
    if (OptionMenu::IsOpen())
    {
        OptionMenu::Close();
        AudioManager::Instance().SetPaused(false);
    }
}

bool GameScene::UpdateOptionMenu()
{
    const bool wasOpen = OptionMenu::IsOpen();

    // ESCはプレイヤー視点(ゲーム画面)の時だけ受け付ける。F5のデバッグ用フリーカメラ中はエディタ操作を優先する
    if (m_fullscreenGame && Input::Instance().IsKeyTrigger(DirectX::Keyboard::Keys::Escape))
    {
        if (wasOpen) OptionMenu::Close();
        else         OptionMenu::Open();
    }

    OptionMenu::Draw(); // 「閉じる」ボタンでもここで閉じる

    const bool isOpen = OptionMenu::IsOpen();
    if (isOpen != wasOpen) SetPaused(isOpen);
    return isOpen;
}

void GameScene::SetPaused(bool paused)
{
    // ループ再生中の足音やゴーストの音も含めて全て止める
    AudioManager::Instance().SetPaused(paused);

    if (paused) {
        Input::Instance().SetMouseModeAbsolute(); // カーソルを出してスライダーを操作できるようにする
        m_isCameraDragging = false;
    }
    else if (m_fullscreenGame) {
        Input::Instance().SetMouseModeRelative();
    }
}

void GameScene::UpdateInput()
{
    if (Input::Instance().IsKeyTrigger(DirectX::Keyboard::Keys::Space))
    {
        Logger::Instance().AddLog(Logger::LogLevel::Info, "Space pressed!");
    }
}

void GameScene::UpdateCamera()
{
    std::shared_ptr<GameObject> pEditorCameraObj = FindCameras();

    // Relative Mouse Mode Toggle for Editor Free Cam
    if (!m_fullscreenGame) {
        if (Input::Instance().IsMouseRightTrigger() && !ImGui::GetIO().WantCaptureMouse) {
            Input::Instance().SetMouseModeRelative();
            m_isCameraDragging = true;
        } else if (Input::Instance().IsMouseRightRelease() && m_isCameraDragging) {
            Input::Instance().SetMouseModeAbsolute();
            m_isCameraDragging = false;
        }
    } else {
        m_isCameraDragging = true; // In game mode, camera is always controlled
    }

    UpdateCameraControl(pEditorCameraObj);
}

TransformData* GameScene::GetEditorCameraTransform()
{
    if (m_editorCameraEntity == INVALID_ENTITY)
    {
        return nullptr;
    }
    return GameManager::Instance().GetECS().TryGetComponent<TransformData>(m_editorCameraEntity);
}

void GameScene::UpdateBenchmark(float deltaTime)
{
    // エディターの自由カメラ(MainCamera)を経路で動かし、ゲームと同じ描画(RenderFrame(..., false))で測る
    FindCameras();
    BenchmarkRunner::Instance().Update(deltaTime, GetEditorCameraTransform());

    // ゲームの進行は止める(経過時間0で更新し、入力も渡さない)。Transformとカメラの行列は更新する
    Input::Instance().SetGameInputBlocked(true);
    GameManager::Instance().Update(0.0f, Editor::GetScene().get());
    Input::Instance().SetGameInputBlocked(false);
    ParticleManager::Instance().Update(0.0f);
    TryBuildNavMesh();

    Render();
}

std::shared_ptr<GameObject> GameScene::FindCameras()
{
    auto& ecs = GameManager::Instance().GetECS();
    m_editorCameraEntity = INVALID_ENTITY;
    m_gameCameraEntity = INVALID_ENTITY;
    std::shared_ptr<GameObject> pEditorCameraObj = nullptr;

    std::function<void(const std::shared_ptr<GameObject>&)> findCameras = [&](const std::shared_ptr<GameObject>& obj) {
        if (auto* pCam = ecs.TryGetComponent<CameraData>(obj->GetEntityID()))
        {
            // Debug Preview Cameraはデバッグ専用の独立したカメラ(GameScene::RenderDebugPreviewCamera
            // が別RTに描画する)なので、エディタ/ゲームの本編カメラ選定には一切関与させない。
            // これを除外しないと、名前が「MainCamera」でないCameraDataは無条件でm_gameCameraEntityに
            // なってしまうため、プレビュー用に置いた新しいカメラが本来のゲームカメラを乗っ取って
            // 画面全体がそのカメラに切り替わってしまう(操作もできなくなる)。
            if (pCam->m_isDebugPreview)
            {
                // スキップ
            }
            else if (obj->GetName() == "MainCamera")
            {
                m_editorCameraEntity = obj->GetEntityID();
                pEditorCameraObj = obj;

                // エディタカメラにはスクリプトコンポーネントを付けていない前提(フリーカメラの操作はここで直接行う)
            }
            else
            {
                m_gameCameraEntity = obj->GetEntityID();
            }
        }
        for (const auto& child : obj->GetChildren())
        {
            findCameras(child);
        }
    };

    for (auto const& obj : Editor::GetScene()->GetGameObjects())
    {
        findCameras(obj);
    }

    if (m_gameCameraEntity == INVALID_ENTITY) {
        m_gameCameraEntity = m_editorCameraEntity;
    }
    return pEditorCameraObj;
}

void GameScene::UpdateCameraControl(const std::shared_ptr<GameObject>& pEditorCameraObj)
{
    auto& ecs = GameManager::Instance().GetECS();

    // Control Logic
    if (Editor::GetEditorMode() && !m_fullscreenGame)
    {
        // Editor Free Camera
        if (m_editorCameraEntity != INVALID_ENTITY && pEditorCameraObj && m_isCameraDragging)
        {
            auto* pData = ecs.TryGetComponent<TransformData>(pEditorCameraObj->GetEntityID());
            auto* pCamData = ecs.TryGetComponent<CameraData>(pEditorCameraObj->GetEntityID());
            if (pData && pCamData)
            {
                auto& data = *pData;
                auto& camData = *pCamData;

                float rotSpeed = 0.002f;
                data.m_rotation.y += Input::Instance().GetMouseDeltaX() * rotSpeed;
                data.m_rotation.x += Input::Instance().GetMouseDeltaY() * rotSpeed;

                float pitchLimit = DirectX::XMConvertToRadians(89.0f);
                if (data.m_rotation.x > pitchLimit) data.m_rotation.x = pitchLimit;
                if (data.m_rotation.x < -pitchLimit) data.m_rotation.x = -pitchLimit;

                Math::Matrix mRot = Math::Matrix::CreateFromYawPitchRoll(data.m_rotation.y, data.m_rotation.x, data.m_rotation.z);
                Math::Vector3 forward = Math::Vector3::TransformNormal(Math::Vector3(0, 0, 1), mRot);
                Math::Vector3 right = Math::Vector3::TransformNormal(Math::Vector3(1, 0, 0), mRot);
                Math::Vector3 up = Math::Vector3(0, 1, 0);

                Math::Vector3 moveVec = Math::Vector3(0, 0, 0);
                // m_moveSpeedは秒速(m/s)。フレーム単位で足すとFPSが上がるほど速くなるため、経過時間を掛ける
                float moveSpeed = camData.m_moveSpeed * GameTimer::Instance().DeltaTime();

                if (Input::Instance().IsKeyHold('W')) moveVec += forward;
                if (Input::Instance().IsKeyHold('S')) moveVec -= forward;
                if (Input::Instance().IsKeyHold('D')) moveVec += right;
                if (Input::Instance().IsKeyHold('A')) moveVec -= right;
                if (Input::Instance().IsKeyHold('E')) moveVec += up;
                if (Input::Instance().IsKeyHold('Q')) moveVec -= up;

                if (moveVec.LengthSquared() > 0.0f)
                {
                    moveVec.Normalize();
                    data.m_position += moveVec * moveSpeed;
                }
            }
        }
    }
    else
    {
        // Player Control Mode
        std::shared_ptr<GameObject> pPlayerObj = nullptr;
        std::shared_ptr<GameObject> pGameCamObj = nullptr;

        std::function<void(const std::shared_ptr<GameObject>&)> findPlayer = [&](const std::shared_ptr<GameObject>& obj) {
            if (obj->GetName() == "Player") pPlayerObj = obj;
            if (obj->GetEntityID() == m_gameCameraEntity) pGameCamObj = obj;
            for (const auto& child : obj->GetChildren()) findPlayer(child);
        };
        for (auto const& obj : Editor::GetScene()->GetGameObjects()) {
            findPlayer(obj);
        }

        // エディタカメラ(MainCamera)がゲームカメラとして使われていない場合、またはゲームプレイ(全画面)中のみスナップする
        bool shouldSnap = (m_gameCameraEntity != m_editorCameraEntity) || m_fullscreenGame;
        if (pPlayerObj && pGameCamObj && shouldSnap) {
            auto* pPData = ecs.TryGetComponent<TransformData>(pPlayerObj->GetEntityID());
            auto* pCData = ecs.TryGetComponent<TransformData>(pGameCamObj->GetEntityID());
            auto* pCamData = ecs.TryGetComponent<CameraData>(pGameCamObj->GetEntityID());
            if (pPData && pCData && pCamData) {
                auto& pData = *pPData;
                auto& cData = *pCData;
                auto& camData = *pCamData;

                GameSequence* gs = GameSequence::GetInstance();
                GhostAI* catcher = gs ? gs->GetCatcher() : nullptr;
                if (catcher) {
                    // 捕まった: マウス操作を無視して、視点を捕まえたゴーストの顔へ向けて固定する
                    // カメラがPlayerの子の場合m_positionはローカル座標なので、ワールド行列(前フレーム)から目の位置を取る
                    Math::Vector3 toFace = catcher->GetFacePosition() - cData.m_worldMatrix.Translation();
                    float horiz = sqrtf(toFace.x * toFace.x + toFace.z * toFace.z);
                    if (horiz > 0.001f || fabsf(toFace.y) > 0.001f) {
                        float targetYaw = atan2f(toFace.x, toFace.z);
                        float targetPitch = -atan2f(toFace.y, horiz); // pitchは正で下を向く
                        float yawDiff = targetYaw - pData.m_rotation.y;
                        while (yawDiff < -DirectX::XM_PI) yawDiff += DirectX::XM_2PI;
                        while (yawDiff >  DirectX::XM_PI) yawDiff -= DirectX::XM_2PI;
                        // 振り向かされる速さ(大きいほど速い)
                        const float kCaughtTurnSpeed = 8.0f;
                        float t = (std::min)(1.0f, kCaughtTurnSpeed * GameTimer::Instance().DeltaTime());
                        pData.m_rotation.y += yawDiff * t;
                        cData.m_rotation.x += (targetPitch - cData.m_rotation.x) * t;
                    }
                }
                else if (m_isCameraDragging || m_fullscreenGame) {
                    float rotSpeed = 0.002f;
                    pData.m_rotation.y += Input::Instance().GetMouseDeltaX() * rotSpeed;
                    cData.m_rotation.x += Input::Instance().GetMouseDeltaY() * rotSpeed;

                    float pitchLimit = DirectX::XMConvertToRadians(89.0f);
                    if (cData.m_rotation.x > pitchLimit) cData.m_rotation.x = pitchLimit;
                    if (cData.m_rotation.x < -pitchLimit) cData.m_rotation.x = -pitchLimit;
                }

                Math::Matrix playerRot = Math::Matrix::CreateRotationY(pData.m_rotation.y);
                Math::Vector3 forward = Math::Vector3::TransformNormal(Math::Vector3(0, 0, 1), playerRot);
                Math::Vector3 right = Math::Vector3::TransformNormal(Math::Vector3(1, 0, 0), playerRot);

                bool isChild = (pGameCamObj->GetParent() != nullptr);
                // プレイヤーの身体の中心。家を実寸にした時にプレイヤーも1.3倍から等倍(身長1.6m)にしたので、1.0m/1.3
                Math::Vector3 pivotOffset(0, 0.77f, 0);

                // しゃがみ量に応じてカメラを下げる
                // (PlayerはNativeScriptでありECSに独立したComponent型として登録されていないため、
                //  TryGetComponent<Player>()は使えない。NativeScriptData経由でdynamic_castする)
                if (auto* pScriptData = ecs.TryGetComponent<NativeScriptData>(pPlayerObj->GetEntityID())) {
                    if (auto* pPlayerScript = dynamic_cast<Player*>(pScriptData->Instance.get())) {
                        // 完全にしゃがんだ時に目線がPlayerの「しゃがみ目線の高さ」になるだけ下げる
                        const float standEye = camData.m_fpsOffset.y + pivotOffset.y;
                        const float crouchLower = (std::max)(0.0f, standEye - pPlayerScript->GetCrouchEyeHeight());
                        pivotOffset.y -= pPlayerScript->GetCrouchAmount() * crouchLower;
                    }
                }

                if (camData.m_cameraMode == CameraMode::FPS) {
                    if (isChild) {
                        cData.m_position = camData.m_fpsOffset + pivotOffset;
                        cData.m_rotation.y = 0;
                    } else {
                        Math::Vector3 offset = Math::Vector3::TransformNormal(camData.m_fpsOffset + pivotOffset, playerRot);
                        cData.m_position = pData.m_position + offset;
                        cData.m_rotation.y = pData.m_rotation.y;
                    }
                } else if (camData.m_cameraMode == CameraMode::TPS) {
                    Math::Matrix localRot = Math::Matrix::CreateRotationX(cData.m_rotation.x);
                    if (isChild) {
                        Math::Vector3 offset = Math::Vector3::TransformNormal(camData.m_targetOffset, localRot);
                        cData.m_position = pivotOffset + offset;
                        cData.m_rotation.y = 0;
                    } else {
                        Math::Vector3 offset = Math::Vector3::TransformNormal(camData.m_targetOffset, localRot * playerRot);
                        cData.m_position = pData.m_position + pivotOffset + offset;
                        cData.m_rotation.y = pData.m_rotation.y;
                    }
                }
            }
        }
    }

    // Debug Preview Camera: 「Preview Camera」ウィンドウにマウスが乗っている間だけ、右クリック
    // ドラッグでエディタ自由カメラと同じ操作感で動かせるようにする(ShaderEditor内で反射RTを
    // 直接覗くのをやめ、Transformで自由に置けるカメラに置き換えたことに伴う操作方法)。
    {
        auto& camArray = ecs.GetComponentArray<CameraData>();
        Entity previewEntity = INVALID_ENTITY;
        for (size_t i = 0; i < camArray.GetSize(); ++i) {
            if ((camArray.begin() + i)->m_isDebugPreview) { previewEntity = camArray.GetEntityFromIndex(i); break; }
        }

        if (previewEntity != INVALID_ENTITY && Editor::IsPreviewCameraHovered() && Input::Instance().IsMouseRightTrigger()) {
            Input::Instance().SetMouseModeRelative();
            m_isPreviewCameraDragging = true;
        }
        // IsMouseRightRelease()の取りこぼし(フォーカスが外れる等でボタンアップのエッジイベントを
        // 見逃す)でm_isPreviewCameraDraggingがtrueのまま固着すると、マウスの微小なノイズ入力が
        // 毎フレーム蓄積し続け、いつの間にか回転が異常な値(例: Y軸が-1530°等)まで暴走してしまう。
        // エッジイベントに頼らず、「今実際に右クリックが押されているか」を毎フレーム直接見て
        // 判定すれば、取りこぼしがあっても次のフレームで確実に自己修復する。
        if (m_isPreviewCameraDragging && !Input::Instance().IsMouseRightHold()) {
            Input::Instance().SetMouseModeAbsolute();
            m_isPreviewCameraDragging = false;
        }

        if (previewEntity != INVALID_ENTITY && m_isPreviewCameraDragging)
        {
            auto* pData = ecs.TryGetComponent<TransformData>(previewEntity);
            auto* pCamData = ecs.TryGetComponent<CameraData>(previewEntity);
            if (pData && pCamData)
            {
                auto& data = *pData;
                auto& camData = *pCamData;

                float rotSpeed = 0.002f;
                data.m_rotation.y += Input::Instance().GetMouseDeltaX() * rotSpeed;
                data.m_rotation.x += Input::Instance().GetMouseDeltaY() * rotSpeed;

                float pitchLimit = DirectX::XMConvertToRadians(89.0f);
                if (data.m_rotation.x > pitchLimit) data.m_rotation.x = pitchLimit;
                if (data.m_rotation.x < -pitchLimit) data.m_rotation.x = -pitchLimit;

                Math::Matrix mRot = Math::Matrix::CreateFromYawPitchRoll(data.m_rotation.y, data.m_rotation.x, data.m_rotation.z);
                Math::Vector3 forward = Math::Vector3::TransformNormal(Math::Vector3(0, 0, 1), mRot);
                Math::Vector3 right = Math::Vector3::TransformNormal(Math::Vector3(1, 0, 0), mRot);
                Math::Vector3 up = Math::Vector3(0, 1, 0);

                Math::Vector3 moveVec = Math::Vector3(0, 0, 0);
                // m_moveSpeedは秒速(m/s)。フレーム単位で足すとFPSが上がるほど速くなるため、経過時間を掛ける
                float moveSpeed = camData.m_moveSpeed * GameTimer::Instance().DeltaTime();

                if (Input::Instance().IsKeyHold('W')) moveVec += forward;
                if (Input::Instance().IsKeyHold('S')) moveVec -= forward;
                if (Input::Instance().IsKeyHold('D')) moveVec += right;
                if (Input::Instance().IsKeyHold('A')) moveVec -= right;
                if (Input::Instance().IsKeyHold('E')) moveVec += up;
                if (Input::Instance().IsKeyHold('Q')) moveVec -= up;

                if (moveVec.LengthSquared() > 0.0f)
                {
                    moveVec.Normalize();
                    data.m_position += moveVec * moveSpeed;
                }
            }
        }
    }
}

void GameScene::TryBuildNavMesh()
{
    if (NavMeshManager::Instance().IsBuilt()) return;

    auto gs = GameSequence::GetInstance();
    if (!gs) return; // GameSequence::Start() has not populated the room list yet, retry next frame

    // 部屋同士のつながり(開口部)は家のモデルへのレイキャストとドアの位置から決めるので、家のモデルが
    // 読み込み終わるまで待つ。読み込めないままNavMesh無しになるのを避け、一定時間待ったら判定なしで作る。
    const float kMaxStageWait = 10.0f;
    if (!NavMeshManager::IsStageCollisionReady() && m_navMeshWaitTime < kMaxStageWait) {
        m_navMeshWaitTime += GameTimer::Instance().DeltaTime();
        return;
    }

    for (RoomArea* room : gs->GetRooms()) {
        if (!room) continue;
        auto pObj = room->GetGameObject();
        Logger::Instance().AddLog(Logger::LogLevel::Info,
            "[GameScene] Room bounds: %s min=(%.2f,%.2f,%.2f) max=(%.2f,%.2f,%.2f)",
            pObj ? pObj->GetName().c_str() : "?",
            room->m_min.x, room->m_min.y, room->m_min.z,
            room->m_max.x, room->m_max.y, room->m_max.z);
    }

    if (NavMeshManager::Instance().BuildManualNavMesh(gs->GetRooms())) {
        Logger::Instance().AddLog(Logger::LogLevel::Info, "[GameScene] NavMesh (manual, room-based) built.");

        // Log reachability between every room pair, so problems are visible immediately in the log
        const auto& rooms = gs->GetRooms();
        for (size_t i = 0; i < rooms.size(); ++i) {
            if (!rooms[i]) continue;
            std::string reachableNames;
            for (size_t j = 0; j < rooms.size(); ++j) {
                if (i == j || !rooms[j]) continue;
                if (NavMeshManager::Instance().IsReachable(rooms[i]->GetCenter(), rooms[j]->GetCenter())) {
                    if (!reachableNames.empty()) reachableNames += ", ";
                    auto pObj = rooms[j]->GetGameObject();
                    reachableNames += pObj ? pObj->GetName() : "?";
                }
            }
            auto pSelfObj = rooms[i]->GetGameObject();
            std::string selfName = pSelfObj ? pSelfObj->GetName() : "?";
            Logger::Instance().AddLog(Logger::LogLevel::Info,
                "[GameScene] NavMesh room reachability: %s (y=%.1f) -> [%s]",
                selfName.c_str(), rooms[i]->GetCenter().y, reachableNames.c_str());
        }
    }
}

void GameScene::Render()
{
    Renderer::BeginFrame();

    auto* pCmdList = GraphicsDevice::Instance().GetCmdList();

    auto renderSystem = GameManager::Instance().GetRenderSystem();
    if (renderSystem) {
        PROFILE_CPU_SCOPE("Shadow");
        PROFILE_GPU_SCOPE(pCmdList, "Shadow");
        renderSystem->RenderShadow();
    }

    if (BenchmarkRunner::Instance().IsActive())
    {
        // エディターのUIは描かず、ゲームと同じ見え方で描く
        RenderFrame(m_editorCameraEntity, false);
        BenchmarkRunner::Instance().DrawOverlay();
    }
    else if (m_fullscreenGame) {
        RenderGame();
        Editor::DrawProfilerOverlay(); // F3で切り替え - エディタモードではRenderEditor()のフルUIで既に表示される
    }
    else
        RenderEditor();

    RenderDebugPreviewCamera();

    Renderer::EndFrame();
}

void GameScene::RenderDebugPreviewCamera()
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    if (!renderSystem) return;

    auto* pPreviewRT = Renderer::GetDebugPreviewRenderTarget();
    if (!pPreviewRT) return;

    // CameraData.m_isDebugPreviewを立てたカメラを探す。複数見つかった場合は「最後(＝Entity番号が
    // 一番大きい=一番新しく作られた)もの」を使う。過去にGameObjectを削除/親子関係変更した際、
    // ECS側にコンポーネントだけ孤児として残ってしまうケースがあり(表示上は1つしか無いのに実際は
    // 複数ある)、それが古い方から見つかって優先されてしまう事故を避けるため。
    auto& ecs = GameManager::Instance().GetECS();
    auto& camArray = ecs.GetComponentArray<CameraData>();
    Entity previewCameraEntity = INVALID_ENTITY;
    for (size_t i = 0; i < camArray.GetSize(); ++i)
    {
        if ((camArray.begin() + i)->m_isDebugPreview)
        {
            Entity e = camArray.GetEntityFromIndex(i);
            if (previewCameraEntity == INVALID_ENTITY || e > previewCameraEntity) previewCameraEntity = e;
        }
    }

    if (previewCameraEntity == INVALID_ENTITY) return;

    // RenderScene()は内部でRenderSystem::m_cameraEntityを書き換える(フラスタムカリング等が
    // 参照するため)。プレビュー描画のためにこれを一時的に差し替えたら、他の処理(ポストプロセス等)
    // が本来のメインカメラだと思って読んでいる値を壊さないよう、必ず元に戻す。
    Entity savedCameraEntity = renderSystem->GetCameraEntity();

    // ルーム単位のカリング(RoomVisibilityManager)は「今どの部屋にいるか」を基準に間引くため、
    // 自由に置いたプレビューカメラがどの部屋にも属さない座標にあると全て非表示になってしまう。
    // デバッグ用途では常にシーン全体が見えてほしいので、この描画の間だけ無効化する。
    bool savedRoomCulling = RenderSystem::s_enableRoomCulling;
    bool savedFrustumCulling = RenderSystem::s_enableFrustumCulling;
    RenderSystem::s_enableRoomCulling = false;
    RenderSystem::s_enableFrustumCulling = false; // 念のため視錐台カリングも無効化して切り分ける

    // RenderScene(cameraEntity, pRT)はpRTを渡された時、SetRenderTarget()でバインドするだけで
    // 中身(カラー・深度)を一切クリアしない(呼び出し側が既にクリア済みという前提の設計)。
    // このRTは毎フレーム使い回しなので、クリアせずに描くと前フレームの深度バッファが残ったまま
    // 新しいジオメトリの深度テストと衝突し、実質何も更新されないように見えるバグになる。
    GraphicsDevice::Instance().SetRenderTarget(pPreviewRT);
    pPreviewRT->Clear(0.0f, 0.0f, 0.0f, 1.0f);

    renderSystem->RenderScene(previewCameraEntity, pPreviewRT);

    RenderSystem::s_enableRoomCulling = savedRoomCulling;
    RenderSystem::s_enableFrustumCulling = savedFrustumCulling;
    renderSystem->SetCameraEntity(savedCameraEntity);

    // RenderScene(previewCameraEntity, pPreviewRT)が小さいプレビュー用RT(640x360)を
    // レンダーターゲットにバインドしたままなので、ここで戻さないと直後のRenderer::EndFrame()の
    // ImGui描画がそのオフスクリーンRTに描かれてしまい、画面(バックバッファ)からImGuiパネルが
    // 全て消えたように見える(ゲーム自体は別経路で既にバックバッファへ合成済みなので普通に動き続ける)。
    GraphicsDevice::Instance().SetBackBuffer();
    Renderer::BindDefaultViewport();
}

void GameScene::RenderGame()
{
    RenderFrame(m_gameCameraEntity, false);
}

void GameScene::RenderFrame(Entity cameraEntity, bool isEditor)
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    auto spriteRenderSystem = GameManager::Instance().GetSpriteRenderSystem();
    if (!renderSystem || !spriteRenderSystem) return;

    auto* pSceneHDR = Renderer::GetSceneHDRRenderTarget();
    RenderGraph& graph = m_renderGraph;
    const bool hasCamera = (cameraEntity != INVALID_ENTITY);
    using Profiling = RenderGraph::Profiling;

    // エディターのカメラはエディターの表示ガンマ、ゲームのカメラはプレイヤーの明るさで仕上げる(描き終えたらゲームに戻す)
    ShaderManager::Instance().SetEditorView(isEditor);

    // ゲームでカメラがまだ無いとき(読み込み中など)は、画面を黒にするだけ
    if (!hasCamera && !isEditor)
    {
        graph.AddPass("Clear", []() { GraphicsDevice::Instance().ClearBackBuffer(0.0f, 0.0f, 0.0f, 1.0f); });
        graph.Execute();
        return;
    }

    // エディターはカメラが無くてもポストを通して背景の色を出すので、シーンの色と深度を先にクリアする
    if (isEditor)
    {
        graph.AddPass("SceneClear", [pSceneHDR]()
        {
            GraphicsDevice::Instance().SetRenderTarget(pSceneHDR);
            pSceneHDR->Clear(0.1f, 0.1f, 0.2f, 1.0f);
        });
    }

    if (hasCamera)
    {
        // ライトと室内判定・反射プローブとDDGIの範囲(シェーダーの定数)を、このフレームのカメラで決める
        graph.AddPass("UpdateLights", [this, cameraEntity]() { UpdateLights(cameraEntity); });
        // 以下の3つは、中でそれぞれの名前で時間を計っている
        graph.AddPass("LocalLightShadows", [this]() { RenderLocalLightShadows(); }, {}, Profiling::None);
        graph.AddPass("GlobalIllumination", [this]() { UpdateGlobalIllumination(); }, {}, Profiling::None);
        graph.AddPass("ReflectionProbe", [this]() { CaptureReflectionProbe(); }, {}, Profiling::None);
        graph.AddPass("TemporalSetup", [this, cameraEntity]() { BeginTemporalFrame(cameraEntity); });
        // 深度プリパス: シーンの深度と、SSAO・SSR用の法線を描く。メインの不透明の描画はこの深度にEQUALで描く
        graph.AddPass("DepthPrepass", [renderSystem, cameraEntity, pSceneHDR]()
        {
            renderSystem->RenderNormalPrepass(cameraEntity, Renderer::GetNormalPrepassRenderTarget(), pSceneHDR);
        }, {}, Profiling::None);
        graph.AddPass("SSAO", [this, cameraEntity]() { RenderSSAO(cameraEntity); });
        // ReflectionComponent::PreDraw()がここで平面の位置/法線をワールド空間へ変換する。
        // RenderReflection()より後に呼ぶと、1フレーム遅れた(古い)平面の情報を使ってしまう
        graph.AddPass("ScriptPreDraw", []()
        {
            if (auto scriptSystem = GameManager::Instance().GetScriptSystem())
            {
                scriptSystem->PreDraw();
            }
        });
        // ゲームは深度をプリパスで描いたので、色だけをクリアする(エディターは最初にクリア済み)
        if (!isEditor)
        {
            graph.AddPass("SceneClear", [pSceneHDR]()
            {
                GraphicsDevice::Instance().SetRenderTarget(pSceneHDR);
                pSceneHDR->ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            });
        }
        graph.AddPass("Reflection", [renderSystem, cameraEntity]() { renderSystem->RenderReflection(cameraEntity); });
        graph.AddPass("Scene", [renderSystem, cameraEntity, pSceneHDR]() { renderSystem->RenderScene(cameraEntity, pSceneHDR, true); },
            { { pSceneHDR->GetResource(), D3D12_RESOURCE_STATE_RENDER_TARGET }, { pSceneHDR->GetDepthResource(), D3D12_RESOURCE_STATE_DEPTH_WRITE } });
        // ゲームはプレイヤーのUI・クリアの表示など、エディターはデバッグの線も描く
        graph.AddPass("ScriptDraw", []()
        {
            if (auto scriptSystem = GameManager::Instance().GetScriptSystem())
            {
                scriptSystem->Draw();
            }
        });
        if (isEditor)
        {
            graph.AddPass("DebugDraw", [cameraEntity]()
            {
                NavMeshManager::Instance().DrawDebugMesh();
                CollisionManager::Instance().DrawDebugWires(0, 0, static_cast<float>(Renderer::GetRenderWidth()), static_cast<float>(Renderer::GetRenderHeight()), cameraEntity);
            });
        }
        // 速度(TAA・モーションブラー用)。中で時間を計っている
        graph.AddPass("Velocity", [this, renderSystem, cameraEntity, pSceneHDR]()
        {
            renderSystem->RenderVelocity(cameraEntity, pSceneHDR);
            EndTemporalFrame();
        }, {}, Profiling::None);
        // GIのプローブを球で描く(デバッグビューで表示をオンにしたとき、エディターのカメラだけ)。中で時間を計っている
        if (isEditor)
        {
            graph.AddPass("ProbeView", [cameraEntity, pSceneHDR]()
            {
                if (auto* pCamera = GameManager::Instance().GetECS().TryGetComponent<CameraData>(cameraEntity))
                {
                    ProbeViewer::Instance().Render(pSceneHDR, pCamera->m_viewMatrix, pCamera->m_projMatrix);
                }
            }, {}, Profiling::None);
        }
    }

    // ポスト(SSR・霧・TAA・モーションブラー・自動露出・ブルーム・DOF・ゴッドレイ・トーンマップ)。中で時間を計っている
    const float clearValue = isEditor ? 0.1f : 0.0f;
    const float clearBlue = isEditor ? 0.2f : 0.0f;
    graph.AddPass("PostProcess", [this, cameraEntity, clearValue, clearBlue]() { DoPostProcess(cameraEntity, clearValue, clearValue, clearBlue); }, {}, Profiling::None);

    // シェーダーエディターの「バッファの一覧」を開いている間だけ、途中のバッファを見える色にする。中で時間を計っている
    if (hasCamera)
    {
        graph.AddPass("BufferView", [cameraEntity]()
        {
            if (auto* pCamera = GameManager::Instance().GetECS().TryGetComponent<CameraData>(cameraEntity))
            {
                BufferViewer::Instance().Dispatch(pCamera->m_projMatrix);
            }
        }, {}, Profiling::None);
    }
    // シェーダーエディターのマテリアルの球(パネルが頼んだ分だけ描く)。中で時間を計っている
    graph.AddPass("MaterialPreview", []() { MaterialPreview::Instance().Dispatch(); }, {}, Profiling::None);
    // シェーダーエディターの「影の中身」を開いている間だけ、影の深度を見える色にする。中で時間を計っている
    graph.AddPass("ShadowView", []() { ShadowViewer::Instance().Dispatch(); }, {}, Profiling::None);

    // UI(スプライト)はウィンドウ解像度のバックバッファに、ポストの後で合成する。
    // HDRのシーンに描くと、トーンマップやsRGBのエンコードがUIの色にも掛かってしまうため
    graph.AddPass("Sprite", [spriteRenderSystem]() { spriteRenderSystem->Render(); });

    graph.Execute();
    ShaderManager::Instance().SetEditorView(false);
}

void GameScene::BeginTemporalFrame(Entity cameraEntity)
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    auto& ecs = GameManager::Instance().GetECS();
    auto* pCamera = ecs.TryGetComponent<CameraData>(cameraEntity);
    if (!renderSystem || !pCamera)
    {
        return;
    }

    // カメラが切り替わった・瞬間移動した(1フレームで3m以上)ときは、前のフレームとつながらないので履歴を捨てる
    constexpr float kTeleportDistance = 3.0f;
    const Math::Vector3 cameraPosition = pCamera->m_viewMatrix.Invert().Translation();
    if (cameraEntity != m_temporalCameraEntity ||
        Math::Vector3::DistanceSquared(cameraPosition, m_temporalCameraPosition) > kTeleportDistance * kTeleportDistance)
    {
        MotionVectors::Instance().InvalidateHistory();
        TemporalAA::Instance().InvalidateHistory();
        VolumetricFog::Instance().InvalidateHistory();
    }
    m_temporalCameraEntity = cameraEntity;
    m_temporalCameraPosition = cameraPosition;

    const auto& postProcessSettings = ShaderManager::Instance().GetPostProcessSettings();
    const Math::Vector2 jitter = TemporalAA::Instance().BeginFrame(postProcessSettings.EnableTAA, Renderer::GetRenderWidth(), Renderer::GetRenderHeight());
    MotionVectors::Instance().BeginFrame(pCamera->m_viewMatrix, pCamera->m_projMatrix, TemporalAA::ApplyJitter(pCamera->m_projMatrix, jitter));
    renderSystem->SetProjectionJitter(jitter);
}

void GameScene::EndTemporalFrame()
{
    if (auto renderSystem = GameManager::Instance().GetRenderSystem())
    {
        renderSystem->SetProjectionJitter(Math::Vector2::Zero);
    }
}

void GameScene::UpdateLights(Entity cameraEntity)
{
    auto lightSystem = GameManager::Instance().GetLightSystem();
    if (!lightSystem) return;

    Math::Vector3 camPos = Math::Vector3::Zero;
    auto& ecs = GameManager::Instance().GetECS();
    if (auto* pTrans = ecs.TryGetComponent<TransformData>(cameraEntity))
    {
        camPos = pTrans->m_worldMatrix.Translation();
    }
    // 局所光源の影の枠は、この後のライトのシステムが近い順に要求する
    LocalShadowManager::Instance().BeginFrame();
    lightSystem->Update(GameTimer::Instance().DeltaTime(), camPos);

    if (auto spotLightSystem = GameManager::Instance().GetSpotLightSystem())
    {
        spotLightSystem->Update(camPos);
    }

    // 室内判定: RoomAreaのAABB(余白付き)をシェーダーへ送る。範囲内は外の光を受けなくなる。
    constexpr int kMaxIndoorVolumes = 16;
    const auto& lighting = ShaderManager::Instance().GetLightingSettings();
    auto& lightData = ShaderManager::Instance().GetMutableLightData();
    int indoorCount = 0;
    if (lighting.EnableIndoorMask)
    {
        if (auto gs = GameSequence::GetInstance())
        {
            const float m = lighting.IndoorMargin;
            for (RoomArea* room : gs->GetRooms())
            {
                if (!room) continue;
                if (indoorCount >= kMaxIndoorVolumes)
                {
                    static bool s_warned = false;
                    if (!s_warned)
                    {
                        Logger::Instance().AddLog(Logger::LogLevel::Warning,
                            "[GameScene] More than %d RoomAreas - the rest are not treated as indoor.", kMaxIndoorVolumes);
                        s_warned = true;
                    }
                    break;
                }
                lightData.IndoorMin[indoorCount] = { room->m_min.x - m, room->m_min.y - m, room->m_min.z - m, 0.0f };
                lightData.IndoorMax[indoorCount] = { room->m_max.x + m, room->m_max.y + m, room->m_max.z + m, 0.0f };
                ++indoorCount;
            }
        }
    }
    lightData.IndoorCount = indoorCount;
    // レイトレースの影と反射は、加速構造を作った後(UpdateGlobalIllumination)で有効にする
    lightData.RaytracingTLASIndex = -1;
    lightData.RaytracingGeometryIndex = -1;
    lightData.RaytracingFlags = 0;

    // 反射プローブ: 部屋ごとに1つ。箱は室内判定と同じ余白で広げ、壁や床の面が箱の内側に入るようにする
    {
        // 毎フレーム確保しないよう、配列を使い回す(メインスレッドからしか呼ばない)
        static std::vector<ReflectionProbes::Volume> s_volumes;
        std::vector<ReflectionProbes::Volume>& volumes = s_volumes;
        volumes.clear();
        if (auto gs = GameSequence::GetInstance())
        {
            const float margin = lighting.IndoorMargin;
            for (RoomArea* room : gs->GetRooms())
            {
                if (!room) continue;
                ReflectionProbes::Volume volume;
                volume.min = { room->m_min.x - margin, room->m_min.y - margin, room->m_min.z - margin };
                volume.max = { room->m_max.x + margin, room->m_max.y + margin, room->m_max.z + margin };
                volume.margin = margin;
                volumes.push_back(volume);
            }
        }
        auto& probes = ReflectionProbes::Instance();
        probes.SetVolumes(volumes);
        probes.FillShaderData(lightData, ShaderManager::Instance().GetExposure());

        // DDGIのプローブは、全部の部屋をまとめた範囲に並べる
        auto& ddgi = DDGIVolume::Instance();
        if (!volumes.empty())
        {
            Math::Vector3 boundsMin = volumes[0].min;
            Math::Vector3 boundsMax = volumes[0].max;
            for (const ReflectionProbes::Volume& volume : volumes)
            {
                boundsMin = Math::Vector3::Min(boundsMin, volume.min);
                boundsMax = Math::Vector3::Max(boundsMax, volume.max);
            }
            ddgi.SetBounds(boundsMin, boundsMax);
        }
        ddgi.FillShaderData(lightData);
    }
}

void GameScene::UpdateGlobalIllumination()
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    if (!renderSystem || !RaytracingScene::Instance().IsSupported())
    {
        return;
    }
    auto* pCmdList = GraphicsDevice::Instance().GetCmdList();
    PROFILE_CPU_SCOPE("GlobalIllumination");
    PROFILE_GPU_SCOPE(pCmdList, "GlobalIllumination");
    renderSystem->BuildRaytracingScene();
    auto& shaderManager = ShaderManager::Instance();
    DDGIVolume::Instance().Update(shaderManager.GetLightData(), shaderManager.GetSystemData());

    // 描画のシェーダーからのレイトレース(影は画質が「高」以上で設定がオンのとき、反射は画質の設定)。
    // ピクセルシェーダーがシェーダーモデル6.6でコンパイルされているときだけ使われる
    const RaytracingScene& scene = RaytracingScene::Instance();
    auto& lightData = shaderManager.GetMutableLightData();
    lightData.RaytracingTLASIndex = scene.GetTLASIndex();
    lightData.RaytracingGeometryIndex = scene.GetGeometryInfoIndex();
    uint32_t flags = 0;
    if (shaderManager.GetRendererSettings().EnableRaytracedShadows && QualitySettings::GetLevel() >= QualityLevel::High)
    {
        flags |= 1u;
    }
    if (QualitySettings::GetCurrent().raytracedReflections)
    {
        flags |= 2u;
    }
    lightData.RaytracingFlags = flags;
    ++lightData.RaytracingFrame;
}

void GameScene::CaptureReflectionProbe()
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    auto& probes = ReflectionProbes::Instance();
    Math::Matrix view;
    Math::Matrix projection;
    RenderTarget* pTarget = nullptr;
    if (!renderSystem || !probes.BeginFaceCapture(view, projection, pTarget))
    {
        return;
    }
    auto* pCmdList = GraphicsDevice::Instance().GetCmdList();
    PROFILE_CPU_SCOPE("ReflectionProbe");
    PROFILE_GPU_SCOPE(pCmdList, "ReflectionProbe");

    // SSAOは画面のテクスチャで、プローブの視点とは合わないので、遮蔽なし(1)にしておく。
    // このフレームのSSAOは、この後のRenderSSAOで描き直される
    auto* pSSAO = Renderer::GetSSAORenderTarget(0);
    GraphicsDevice::Instance().SetRenderTarget(pSSAO);
    pSSAO->Clear(1.0f, 1.0f, 1.0f, 1.0f);
    GraphicsDevice::Instance().TransitionToSRV(pSSAO);

    // メインのカメラの視点を、描いた後に戻す(フラスタムカリングなどが参照するため)
    const Entity savedCameraEntity = renderSystem->GetCameraEntity();
    RenderSystem::SceneView sceneView;
    sceneView.view = view;
    sceneView.projection = projection;
    sceneView.cullingProjection = projection;
    sceneView.isProbeCapture = true;
    renderSystem->RenderSceneView(sceneView, pTarget);
    renderSystem->SetCameraEntity(savedCameraEntity);

    probes.EndFaceCapture(ShaderManager::Instance().GetExposure());
}

void GameScene::RenderLocalLightShadows()
{
    // 影の枠はUpdateLights()の中でライトのシステムが割り当て済み。中身が古い枠だけを描き直す
    if (auto renderSystem = GameManager::Instance().GetRenderSystem())
    {
        renderSystem->RenderLocalLightShadows();
    }
}

void GameScene::RenderSSAO(Entity cameraEntity)
{
    auto renderSystem = GameManager::Instance().GetRenderSystem();
    if (!renderSystem || cameraEntity == INVALID_ENTITY) return;

    auto& ssaoSettings = ShaderManager::Instance().GetSSAOSettings();
    auto* pSSAORaw = Renderer::GetSSAORenderTarget(0);
    auto* pSSAOBlur = Renderer::GetSSAORenderTarget(1);

    if (!ssaoSettings.EnableSSAO)
    {
        // 無効時はAO=1(遮蔽なし)を維持する。LitShaderは毎フレームこのRT(index0)を読むため。
        GraphicsDevice::Instance().SetRenderTarget(pSSAORaw);
        pSSAORaw->Clear(1.0f, 1.0f, 1.0f, 1.0f);
        GraphicsDevice::Instance().TransitionToSRV(pSSAORaw);
        return;
    }

    // 法線と深度は、直前の深度プリパス(RenderNormalPrepass)で描いてある
    auto* pNormalRT = Renderer::GetNormalPrepassRenderTarget();

    auto& ssaoShader = ShaderLibrary::Instance().Get<SSAOShader>();
    SSAOShader::Params params;
    params.Radius = ssaoSettings.Radius;
    params.Bias = ssaoSettings.Bias;
    params.Power = ssaoSettings.Power;
    params.Intensity = ssaoSettings.Intensity;
    ssaoShader.Draw(pNormalRT, pSSAORaw, params);

    // Bloomのブラーパイプラインを再利用して軽くぼかす(SSAO特有のノイズを均す)。
    // index0(raw)→index1(H)→index0(V)の順で処理するので、最終結果は必ずindex0に戻る
    // (LitShader.cppのt12バインドがindex0を読む前提と対応させている)。
    auto& bloomShader = ShaderLibrary::Instance().Get<BloomShader>();
    CBufferData::PostProcess blurData = {};
    blurData.BlurRadius = 1.5f;
    GraphicsDevice::Instance().TransitionToSRV(pSSAORaw);
    bloomShader.DrawBlur(pSSAORaw, pSSAOBlur, blurData, 1.0f, 0.0f);
    GraphicsDevice::Instance().TransitionToSRV(pSSAOBlur);
    bloomShader.DrawBlur(pSSAOBlur, pSSAORaw, blurData, 0.0f, 1.0f);
    GraphicsDevice::Instance().TransitionToSRV(pSSAORaw);
}

void GameScene::DoPostProcess(Entity cameraEntity, float clearR, float clearG, float clearB)
{
    auto* pCmdList = GraphicsDevice::Instance().GetCmdList();
    PROFILE_CPU_SCOPE("PostProcess");
    PROFILE_GPU_SCOPE(pCmdList, "PostProcess");

    auto* pSceneHDR = Renderer::GetSceneHDRRenderTarget();
    auto& bloomShader = ShaderLibrary::Instance().Get<BloomShader>();
    auto& postProcessShader = ShaderLibrary::Instance().Get<PostProcessShader>();

    // DOFの深度リニア化に使うNear/Farを、実際に描画したカメラの値へ同期
    if (cameraEntity != INVALID_ENTITY)
    {
        auto& ecs = GameManager::Instance().GetECS();
        if (auto* pCamData = ecs.TryGetComponent<CameraData>(cameraEntity))
        {
            ShaderManager::Instance().SetCameraNearFar(pCamData->m_nearZ, pCamData->m_farZ);
            ShaderManager::Instance().SetCameraProjection(pCamData->m_projMatrix);
        }
    }

    const auto& postProcessSettings = ShaderManager::Instance().GetPostProcessSettings();
    const auto& postProcessData = ShaderManager::Instance().GetPostProcessData();

    // 0. SSR (Opaque材質向け) - 専用のG-Bufferパスを追加せず、NormalPrepass(SSAO用)の法線+深度と
    // Opaqueパスのカラーコピーを再利用してシーンHDRへ加算合成する。ガラス限定のSSR(LitShader内)
    // とは別物で、床・タイル等のOpaque材質に効く。RenderScene直後、まだpSceneHDRがRENDER_TARGET
    // 状態のこのタイミングでだけ加算できる(この後すぐSRVへ遷移してBloom等に読まれるため)。
    auto& rendererSettings = ShaderManager::Instance().GetRendererSettings();
    // リファレンスのパストレーサー(開発用): シーンの色を置き換え、SSR・霧・TAA・モーションブラーは掛けない
    const bool isPathTracing = rendererSettings.EnableReferencePathTracer && PathTracer::Instance().IsAvailable() && cameraEntity != INVALID_ENTITY;
    // デバッグビューで値をそのまま表示するとき(アルベド・法線など)は、色を変える後処理を掛けない
    const bool isRawDebugView = ShaderManager::Instance().IsRawDebugView();
    if (isPathTracing)
    {
        auto& ecs = GameManager::Instance().GetECS();
        if (auto* pCamData = ecs.TryGetComponent<CameraData>(cameraEntity))
        {
            const auto& shaderManager = ShaderManager::Instance();
            PathTracer::Instance().Render(pSceneHDR, pCamData->m_viewMatrix, pCamData->m_projMatrix, rendererSettings.PathTracerMaxBounces,
                shaderManager.GetLightData(), shaderManager.GetSystemData());
        }
    }
    if (rendererSettings.EnableSSR && !isPathTracing && !isRawDebugView)
    {
        auto* pNormalRT = Renderer::GetNormalPrepassRenderTarget();
        auto* pSceneOpaqueCopy = Renderer::GetSceneOpaqueCopyRenderTarget();
        auto& ssrOpaqueShader = ShaderLibrary::Instance().Get<SSROpaqueShader>();
        SSROpaqueShader::Params ssrParams;
        ssrParams.StepSize = rendererSettings.SSRStepSize;
        ssrParams.Intensity = rendererSettings.SSROpaqueIntensity;
        ssrOpaqueShader.Draw(pNormalRT, pSceneOpaqueCopy, pSceneHDR, ssrParams);
    }

    // 0.4 ボリュメトリックフォグ - ライトと影で光る霧を、ピクセルの深さまで積み上げて掛ける。
    // SSRの反射にも掛かるよう、SSRの後に行う
    const auto& fogSettings = ShaderManager::Instance().GetFogSettings();
    if (fogSettings.EnableVolumetricFog && cameraEntity != INVALID_ENTITY && !isPathTracing && !isRawDebugView)
    {
        auto& ecs = GameManager::Instance().GetECS();
        if (auto* pCamData = ecs.TryGetComponent<CameraData>(cameraEntity))
        {
            const auto& shaderManager = ShaderManager::Instance();
            VolumetricFog::Instance().Render(pSceneHDR, pCamData->m_viewMatrix, pCamData->m_projMatrix, fogSettings,
                shaderManager.GetFogExtinction(), shaderManager.GetLightData(), shaderManager.GetSystemData());
        }
    }

    // 0.5 TAA - ジッターで揺らして描いた絵を履歴と混ぜ、ジャギーとちらつきを抑える。
    // SSRまで足し終えたシーンに掛け、ブルームなどはその結果から作る
    if (!isPathTracing)
    {
        TemporalAA::Instance().Resolve(pSceneHDR, postProcessSettings.TAACurrentWeight);
    }

    // 0.55 モーションブラー - シャッターが開いていた時間の分だけ、速度の方向にぼかす
    if (postProcessSettings.EnableMotionBlur && !isPathTracing && !isRawDebugView)
    {
        const float deltaTime = GameTimer::Instance().DeltaTime();
        float shutterFraction = postProcessSettings.MotionBlurShutterAngle / 360.0f;
        if (postProcessSettings.UseCameraSettings)
        {
            shutterFraction = (deltaTime > 0.0f) ? postProcessSettings.ShutterSpeed / deltaTime : 0.0f;
        }
        MotionBlur::Instance().Apply(pSceneHDR, shutterFraction, postProcessSettings.MotionBlurMaxPixels);
    }

    // 0.6 自動露出 - このフレームの明るさを数え、数フレーム前に数えた結果から次のフレームの露出を決める
    {
        auto& autoExposure = AutoExposure::Instance();
        auto& shaderManager = ShaderManager::Instance();
        // エディターがヒストグラムを見ているときも数える
        if (postProcessSettings.EnableAutoExposure || autoExposure.IsHistogramRequested())
        {
            autoExposure.Dispatch(pSceneHDR, shaderManager.GetExposure());
        }
        // ピクセルインスペクター: トーンマッピングの前の値を1画素読み戻す(エディターが求めたときだけ)
        PixelProbe::Instance().Dispatch(pSceneHDR, shaderManager.GetExposure());
        autoExposure.Update(GameTimer::Instance().DeltaTime(), postProcessSettings, shaderManager.GetManualEV100());
    }

    // 1. Bloom Extract (輝度が閾値を超えた部分だけ抽出)
    auto* pExtractRT = Renderer::GetBloomExtractRenderTarget();
    GraphicsDevice::Instance().TransitionToSRV(pSceneHDR);
    bloomShader.DrawExtract(pSceneHDR, pExtractRT, postProcessData);

    // 2. Bloom Blur - 半径(BloomRadius)と反復回数(BloomIterations)はShaderEditorから調整可能。
    // 以前は1/2解像度+固定半径5texel+1回だけだったため、Intensityを上げてもほぼ変化が
    // 見えなかった。1/4解像度化+可変半径+複数回ブラーで画面に広がる量を確保する。
    auto* pBlurRT0 = Renderer::GetBloomBlurRenderTarget(0);
    auto* pBlurRT1 = Renderer::GetBloomBlurRenderTarget(1);
    RenderTarget* pBloomResult = pExtractRT;
    int bloomIterations = std::max(1, postProcessSettings.BloomIterations);
    for (int i = 0; i < bloomIterations; ++i)
    {
        GraphicsDevice::Instance().TransitionToSRV(pBloomResult);
        bloomShader.DrawBlur(pBloomResult, pBlurRT0, postProcessData, 1.0f, 0.0f); // Horizontal
        GraphicsDevice::Instance().TransitionToSRV(pBlurRT0);
        bloomShader.DrawBlur(pBlurRT0, pBlurRT1, postProcessData, 0.0f, 1.0f);     // Vertical
        pBloomResult = pBlurRT1;
    }

    // 3. Depth of Field - 有効な時だけ、シーン全体(閾値なし)をぼかしたコピーを作る。
    // BloomのExtract/Blurパスをそのまま閾値0で使い回しているので専用シェーダーは不要。
    auto* pDofRT0 = Renderer::GetDOFBlurRenderTarget(0);
    RenderTarget* pDofResult = pDofRT0;
    if (postProcessSettings.EnableDOF)
    {
        auto* pDofRT1 = Renderer::GetDOFBlurRenderTarget(1);

        CBufferData::PostProcess dofExtractData = postProcessData;
        dofExtractData.BloomThreshold = 0.0f; // 閾値0 = 素通し(シーン全体をそのままコピー)

        GraphicsDevice::Instance().TransitionToSRV(pSceneHDR);
        bloomShader.DrawExtract(pSceneHDR, pDofRT0, dofExtractData);

        GraphicsDevice::Instance().TransitionToSRV(pDofRT0);
        bloomShader.DrawBlur(pDofRT0, pDofRT1, dofExtractData, 1.0f, 0.0f);
        GraphicsDevice::Instance().TransitionToSRV(pDofRT1);
        bloomShader.DrawBlur(pDofRT1, pDofRT0, dofExtractData, 0.0f, 1.0f);
    }
    GraphicsDevice::Instance().TransitionToSRV(pDofResult);

    // 4. God Rays - 平行光をスクリーン空間に投影した位置から、Bloom結果をラジアルブラーして
    // 光条を作る。新しいシャドウマップ等は使わない軽量な近似。
    auto* pGodRaysRT = Renderer::GetGodRaysRenderTarget();
    if (postProcessSettings.EnableGodRays)
    {
        auto& context = Renderer::GetContext();
        Math::Matrix vp = context.View * context.Projection;
        Math::Vector3 camPos = context.View.Invert().Translation();
        Math::Vector3 dlDir = ShaderManager::Instance().GetLightData().DL_Dir; // シーンへ向かう方向
        Math::Vector3 towardLight = -dlDir;
        Math::Vector3 farPoint = camPos + towardLight * 5000.0f;

        Math::Vector4 clip = Math::Vector4::Transform(Math::Vector4(farPoint.x, farPoint.y, farPoint.z, 1.0f), vp);
        bool lightValid = clip.w > 0.001f;
        float u = 0.5f, v = 0.5f;
        if (lightValid)
        {
            u = (clip.x / clip.w) * 0.5f + 0.5f;
            v = 1.0f - ((clip.y / clip.w) * 0.5f + 0.5f);
        }
        ShaderManager::Instance().SetGodRaysLightScreenPos(u, v, lightValid);

        if (lightValid)
        {
            auto& godRaysShader = ShaderLibrary::Instance().Get<GodRaysShader>();
            // g_EnableGodRaysはSetGodRaysLightScreenPos直後のUpdateConstantBuffersで確定するため、
            // ここではpostProcessDataではなく最新のGetPostProcessData()を使う。
            const auto& godRaysData = ShaderManager::Instance().GetPostProcessData();
            GraphicsDevice::Instance().TransitionToSRV(pBloomResult);
            godRaysShader.Draw(pBloomResult, pGodRaysRT, godRaysData);
            GraphicsDevice::Instance().TransitionToSRV(pGodRaysRT);
        }
    }
    else
    {
        ShaderManager::Instance().SetGodRaysLightScreenPos(0.5f, 0.5f, false);
    }

    // 5. Composite to Back Buffer
    // pSceneHDR自身の深度バッファをDOFのCoC計算用にSRVへ遷移(RenderScene終了時に書き込み用へ
    // 戻されているため)。Draw後はDEPTH_WRITEへ戻し、次フレームの描画に備える。
    GraphicsDevice::Instance().TransitionDepthToSRV(pSceneHDR);
    GraphicsDevice::Instance().TransitionToSRV(pBloomResult);
    // SDRならバックバッファ、HDR出力ならHDRのシーンのRTへ描く
    GraphicsDevice::Instance().SetSceneOutput();
    Renderer::BindDefaultViewport();
    GraphicsDevice::Instance().ClearSceneOutput(clearR, clearG, clearB, 1.0f);
    {
        // リファレンス比較の比べ方は、毎フレームの定数バッファに書く
        CBufferData::PostProcess finalData = postProcessData;
        ReferenceCompare::Instance().FillConstants(finalData);
        postProcessShader.Draw(pSceneHDR, pBloomResult, finalData, pDofResult, pGodRaysRT);

        // スナップショットを頼まれていたら、比べるのを切った最終合成を、スナップショットのRTへもう一度描く
        auto& device = GraphicsDevice::Instance();
        if (RenderTarget* pSnapshot = ReferenceCompare::Instance().BeginSnapshot(static_cast<int>(device.GetBackBufferWidth()), static_cast<int>(device.GetBackBufferHeight())))
        {
            CBufferData::PostProcess snapshotData = postProcessData;
            snapshotData.CompareMode = 0.0f;
            device.SetRenderTarget(pSnapshot);
            Renderer::BindDefaultViewport();
            postProcessShader.Draw(pSceneHDR, pBloomResult, snapshotData, pDofResult, pGodRaysRT);
            ReferenceCompare::Instance().FinishSnapshot();
            device.SetSceneOutput();
        }
    }
    GraphicsDevice::Instance().TransitionDepthToWrite(pSceneHDR);
    // この後のUI(スプライト・ImGui)はバックバッファ(HDR出力のときはUIのRT)へ描く
    GraphicsDevice::Instance().SetBackBuffer();
}

void GameScene::RenderEditor()
{
    RenderFrame(m_editorCameraEntity, true);
    Editor::Draw();
    BenchmarkRunner::Instance().DrawEditorWindow(GetEditorCameraTransform());
}
