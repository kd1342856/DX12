#include "ScriptSystem.h"

void ScriptSystem::Awake()
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            scriptData.Instance->Awake();
        }
    }
}

void ScriptSystem::Start()
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            scriptData.Instance->Start();
        }
    }
}

void ScriptSystem::Update(float deltaTime)
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            // スクリプト種別ごとの内訳(RTTI型名)。ScriptSystem::Updateの合計時間の中で
            // 実際にどのスクリプトがコストを使っているかを見られるようにする。
            PROFILE_CPU_SCOPE(typeid(*scriptData.Instance).name());
            scriptData.Instance->Update(deltaTime);
        }
    }
}

void ScriptSystem::PostUpdate()
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            scriptData.Instance->PostUpdate();
        }
    }
}

void ScriptSystem::PreDraw()
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            scriptData.Instance->PreDraw();
        }
    }
}

void ScriptSystem::Draw()
{
    for (auto const& entity : m_entities) {
        auto& scriptData = m_pCoordinator->GetComponent<NativeScriptData>(entity);
        if (scriptData.Instance) {
            scriptData.Instance->Draw();
        }
    }
}
