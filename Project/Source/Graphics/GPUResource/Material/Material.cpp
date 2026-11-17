#include "Material.h"

void Material::Bind(GraphicsDevice* pDevice)
{
	if (!m_pProgram) return;

	// In the future, this will map to PipelineState or Constant Buffer binding
}
