#pragma once
// Graphics のヘッダーをまとめたもの(Pch.h から読み込まれる)
// 他の .h には Include を書かないので、ここの並びが読み込む順番になる。
// 下にあるヘッダーは上にあるヘッダーの型を使えるが、逆はできない。

// デバイス
#include "Device/FrameResource.h"
#include "Device/Frame/FrameManager.h"
#include "Device/Queue/CommandQueue.h"
#include "Device/Context/CommandContext.h"
#include "Device/Queue/QueueManager.h"
#include "Device/Context/ContextPool.h"
#include "Device/Context/ScopedCommandContext.h"
#include "Device/Context/GraphicsCommandContext.h"
#include "Device/Context/UploadCommandContext.h"
#include "Device/Context/ContextManager.h"
#include "Device/GraphicsDevice.h"
#include "Device/ResourceStateTracker.h"

// バッファ
#include "GPUResource/GPUResource.h"
#include "GPUResource/Buffer/GPUBuffer.h"
#include "GPUResource/Buffer/VertexBuffer.h"
#include "GPUResource/Buffer/IndexBuffer.h"
#include "GPUResource/FrameConstantBufferAllocator/FrameConstantBufferAllocator.h"

// Descriptor Heap
#include "Descriptor/DescriptorAllocator.h"
#include "Descriptor/DescriptorHeapManager.h"

// メッシュのデータ
#include "Geometry/Mesh/MeshData/MeshData.h"

// アセットの型(マテリアルとメッシュが使うので、Graphics の外だがここで読み込む)
#include "../Framework/Manager/Asset/AssetState.h"
#include "../Framework/Manager/Asset/AssetHandle.h"
#include "../Framework/ECS/Components/Data/AnimationData.h"
#include "../Framework/Manager/Asset/AssetData.h"

// マテリアル・メッシュ
#include "GPUResource/Material/Material.h"
#include "Geometry/Mesh/Mesh.h"

// 定数バッファデータ
#include "GPUResource/CBufferData/CBufferData.h"

// テクスチャ
#include "GPUResource/Texture/Texture.h"
#include "GPUResource/GPUTexture/GPUTexture.h"
#include "GPUResource/RenderTarget/RenderTarget.h"

// 深度
#include "GPUResource/DepthStencil/DepthStencil.h"
#include "GPUResource/ShadowMap/ShadowMapArray.h"

// モデル
#include "Geometry/Model/Model.h"

// シェーダーの土台
#include "Shader/RootSignature/RootSignature.h"
#include "Shader/Pipeline/Pipeline.h"
#include "Shader/ShaderReflection/ShaderReflection.h"
#include "Shader/SettingsField.h"
#include "Shader/ShaderSettings.h"
#include "Shader/ShaderManager/ShaderManager.h"
#include "Shader/ComputeShader/ComputeShader.h"

// 描画
#include "Renderer/RenderContext.h"
#include "Renderer/DrawContext.h"
#include "Renderer/EnvironmentBRDF.h"
#include "Renderer/ReflectionProbes.h"
#include "Renderer/DDGIVolume.h"
// Renderer が持つエディターの設定(Graphics の外だがここで読み込む)
#include "../Framework/ImGuiEditor/EditorContext.h"
#include "Renderer/Renderer.h"

// Shader
#include "Shader/GraphicsShader/GraphicsShader.h"
#include "Shader/ShaderLibrary.h"
