#pragma once
// ECS の System をまとめたもの(Pch.h には入れていない。System を登録・更新する .cpp が読み込む)
// RenderSystem.h だけは Pch.h で読み込み済み。
#include "TransformSystem.h"
#include "CameraSystem.h"
#include "AnimationSystem.h"
#include "ScriptSystem.h"
#include "LightSystem.h"
#include "../SpriteRenderSystem/SpriteRenderSystem.h"
