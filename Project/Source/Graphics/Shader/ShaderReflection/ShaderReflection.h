#pragma once

enum class ShaderBindingType {
	CBV,
	SRV,
	UAV,
	Sampler
};

struct ShaderBinding {
	std::string Name;
	ShaderBindingType Type;
	uint32_t BindPoint;
	uint32_t BindCount;
	uint32_t Space;
};

class ShaderReflection
{
public:
	static std::vector<ShaderBinding> Reflect(Microsoft::WRL::ComPtr<IDxcBlob> pShaderBlob);
};