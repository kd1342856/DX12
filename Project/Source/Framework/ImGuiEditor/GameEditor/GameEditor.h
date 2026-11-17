#pragma once
#include "../IEditorPanel.h"

class GameEditor
{
public:
    void Initialize();
    void Draw(EditorContext& ctx);
private:
    std::vector<std::unique_ptr<IEditorPanel>> m_Panels;
};
