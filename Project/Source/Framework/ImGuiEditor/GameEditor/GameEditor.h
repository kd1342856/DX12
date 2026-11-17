#pragma once

class IEditorPanel;

class GameEditor
{
public:
    GameEditor();
    ~GameEditor();

    void Initialize();
    void Draw(EditorContext& ctx);
private:
    std::vector<std::unique_ptr<IEditorPanel>> m_Panels;
};
