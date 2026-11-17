#pragma once

// =============================================
// ECS
// Entity・コンポーネントのデータをまとめたもの(Pch.h から読み込まれる)
// 他の .h には Include を書かないので、ここの並びが読み込む順番になる。
// =============================================

// ECS
#include "Entity/Entity.h"

// ここから先は assert が標準のものに戻る(Pch.h の assert マクロが効くのは Entity.h まで)。
// 以前は ComponentManager.h と System.h が <cassert> を読み込んでいて同じ動きになっていたので、
// 動作を変えないために残している。
#include <cassert>

#include "ComponentManager.h"
#include "CompSystem/System.h"
#include "ECSCommandBuffer.h"
#include "ECSCoordinator.h"

// コンポーネントデータ定義
// (AnimationData.h はアセットの型が使うので Graphics.h で読み込み済み)
#include "Components/Data/TransformData.h"
#include "Components/Data/ModelRenderData.h"
#include "Components/Data/CameraData.h"
#include "Components/Data/ShaderData.h"
#include "Components/Data/SpriteData.h"
#include "../Manager/Collision/CollisionShape.h"
#include "Components/Data/ColliderData.h"
#include "Components/Data/NativeScriptData.h"
#include "Components/Data/PointLightData.h"
#include "Components/Data/SpotLightData.h"

// RenderSystem.h は Framework の Manager を使うので、Pch.h の最後で読み込む
