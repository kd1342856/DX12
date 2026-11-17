#pragma once

class TransformSystem : public SystemBase {
public:
    void Update(float deltaTime) override {}
public:
    void Update(const std::vector<std::shared_ptr<GameObject>>& gameObjects);

private:
    void UpdateRecursive(const std::shared_ptr<GameObject>& obj, const Math::Matrix& parentWorld);
};