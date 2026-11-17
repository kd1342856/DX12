#pragma once
// プリコンパイル済みヘッダー
// 全ての .cpp の先頭で自動的に読み込まれる(プロジェクトの設定の「必ず使用されるインクルード ファイル」)。
// ここと Graphics.h・ECS.h に書いた Include は、他の .h / .cpp に書かなくてよい。
// 他の .h には Include を書かないので、読み込む順番はこの3つのファイルの並びだけで決まる。
// 下にあるヘッダーは上にあるヘッダーの型を使えるが、逆はできない。


// =============================================
// 基本
// =============================================
#pragma comment(lib, "winmm.lib")

#define NOMINMAX
#include <Windows.h>
#include <iostream>
#include <cassert>

#undef assert
#define assert(condition) \
    do { \
        if (!(condition)) { \
            std::ofstream ofs(AppPaths::GetSavedFilePath(L"crash.log"), std::ios::app); \
            ofs << "Assertion failed: " << #condition << "\nFile: " << __FILE__ << "\nLine: " << __LINE__ << "\n\n"; \
            ofs.close(); \
            std::abort(); \
        } \
    } while (false)


#include <wrl.h>
#include <wrl/client.h>

// =============================================
// 標準ライブラリ
// =============================================
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <limits>
#include <new>
#include <utility>
#include <initializer_list>
#include <typeinfo>
#include <typeindex>
#include <string>
#include <string_view>
#include <array>
#include <vector>
#include <deque>
#include <list>
#include <stack>
#include <queue>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <bitset>
#include <optional>
#include <variant>
#include <iterator>
#include <algorithm>
#include <memory>
#include <functional>
#include <random>
#include <chrono>
#include <fstream>
#include <sstream>
#include <locale>
#include <codecvt>
#include <filesystem>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <future>

#define _USE_MATH_DEFINES
#include <math.h>

// =============================================
// Direct3D12
// =============================================
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")

#include <d3d12.h>
#include <d3dcompiler.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <DirectXMath.h>
#include <DirectXCollision.h>

// DirectXTK12
#pragma comment(lib, "DirectXTK12.lib")
#pragma comment(lib, "runtimeobject.lib") // RoGetActivationFactory用
#include <SimpleMath.h>
#include <Keyboard.h>
#include <Mouse.h>
#include <GraphicsMemory.h>
#include <SpriteBatch.h>
#include <Audio.h>

// DirectXTex
#pragma comment(lib, "DirectXTex.lib")
#include <DirectXTex.h>

// =============================================
// その他の外部ライブラリ
// =============================================
#include "ImGui/imgui.h"
#include "ImGui/imgui_impl_dx12.h"
#include "ImGui/imgui_impl_win32.h"

#include "nlohmann/json.hpp"

// TRACY_ENABLE をプロジェクトの定義から外すと、Tracyの呼び出しはすべて消える
#ifdef TRACY_ENABLE
#include "Tracy/tracy/Tracy.hpp"
#include "Tracy/tracy/TracyD3D12.hpp"
#endif

// =============================================
// Framework の土台
// =============================================
// ログ等の出力先(Saved)を解決する。上のassertマクロがこれを使う
#include "Framework/System/AppPaths/AppPaths.h"
#include "Framework/System.h"

// =============================================
// Graphics
// =============================================
#include "Graphics/Graphics.h"

// =============================================
// 入力・時間・ログ・乱数
// =============================================
#include "Framework/DirectX/Utility/Input.h"
#include "Framework/DirectX/Utility/Time.h"
#include "Framework/DirectX/Utility/Logger.h"
#include "Framework/DirectX/Utility/Random.h"

// GDF
#include "Graphics/GDF/GDF.h"

// =============================================
// ECS(Entity・コンポーネントのデータ)
// =============================================
#include "Framework/ECS/ECS.h"

// =============================================
// ECS の型を使う Graphics のヘッダー
// =============================================
#include "Graphics/Shader/LitShader/LitShader.h"
#include "Graphics/Shader/ShadowShader/ShadowShader.h"
#include "Graphics/Shader/SkinningShader/SkinningShader.h"
#include "Graphics/Shader/SkyShader/SkyShader.h"
#include "Graphics/Shader/NormalPrepassShader/NormalPrepassShader.h"
#include "Graphics/Shader/VelocityShader/VelocityShader.h"
#include "Graphics/Shader/ParticleShader/ParticleShader.h"
#include "Graphics/Shader/ShaderCompiler/ShaderCompiler.h"
#include "Graphics/Renderer/MotionVectors.h"
#include "Graphics/Renderer/TemporalAA.h"
#include "Graphics/Renderer/RaytracingScene.h"
#include "Graphics/Renderer/RenderItem.h"
#include "Graphics/Renderer/RenderQueue.h"
#include "Graphics/Renderer/ModelRenderer.h"
#include "Graphics/Renderer/RenderManager.h"
#include "Graphics/Renderer/QualitySettings.h"
#include "Graphics/Shadow/LocalShadowManager.h"

// =============================================
// Framework(Graphics と ECS を使うもの)
// =============================================
#include "Framework/Manager/Asset/MeshManager.h"
#include "Framework/DirectX/Utility/AllocationCounter.h"
#include "Framework/DirectX/Utility/Profiler.h"
#include "Framework/DirectX/Utility/ClassAssembly.h"
#include "Framework/System/JobSystem/JobSystem.h"
#include "Framework/Manager/NavMesh/RoomVisibilityManager.h"
#include "Framework/Manager/Collision/Octree.h"
#include "Framework/Manager/Collision/CollisionManager.h"
#include "Framework/Manager/GameManager.h"
#include "Framework/Manager/Particle/ParticleManager.h"
#include "Framework/ECS/Components/Data/NativeScript.h"
#include "Application/Object/Script/System/ReflectionComponent.h"
#include "Framework/Object/Object.h"
#include "Framework/Object/GameObject.h"

// 描画のSystem(上の全てを使うので最後に読み込む)
#include "Framework/ECS/CompSystem/Systems/RenderSystem.h"

#include "Framework/Manager/Resource/ResourceManager.h"
#include "Framework/ImGuiEditor/Editor/Editor.h"
