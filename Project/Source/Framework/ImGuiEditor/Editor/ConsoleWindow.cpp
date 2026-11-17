#include "../../Manager/Scene/Scene.h"
#include "../../Manager/Scene/SceneManager.h"

// Resolve the GetCurrentScene issue
static std::shared_ptr<Scene> GetCurrentScenePtr() {
    return Editor::GetScene();
}


void Editor::DrawConsole() {
    Logger::Instance().DrawImGuiWindow();
}
