#pragma once
#pragma once

class ScriptSystem : public SystemBase
{
public:
    void Awake();

    void Start();

    void Update(float deltaTime) override;

    void PostUpdate();

    void PreDraw();

    void Draw();
};
