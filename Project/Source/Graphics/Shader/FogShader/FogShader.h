#pragma once

class FogShader : public GraphicsShader
{
public:
    void Create(GraphicsDevice* pGraphicsDevice) override;
    void Draw(float time);
};
