#include "GameEditor.h"
#include "../IEditorPanel.h"

GameEditor::GameEditor() = default;
GameEditor::~GameEditor() = default;

void GameEditor::Initialize()
{

}

void GameEditor::Draw(EditorContext& ctx)
{
    ImGui::Begin("Game Editor");
    for (auto& panel : m_Panels)
    {
        panel->Draw(ctx);
    }
    ImGui::End();
}
