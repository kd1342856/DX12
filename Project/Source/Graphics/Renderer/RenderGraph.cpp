#include "../../Pch.h"
#include "RenderGraph.h"
#include "../../Framework/DirectX/Utility/Profiler.h"

void RenderGraph::AddPass(const char* pName, std::function<void()> execute, std::initializer_list<ResourceUse> uses, Profiling profiling)
{
    Pass& pass = m_passes.emplace_back();
    pass.pName = pName;
    pass.execute = std::move(execute);
    pass.firstUse = static_cast<uint32_t>(m_resourceUses.size());
    pass.useCount = static_cast<uint32_t>(uses.size());
    pass.profiling = profiling;
    m_resourceUses.insert(m_resourceUses.end(), uses.begin(), uses.end());
}

void RenderGraph::Execute()
{
    auto& device = GraphicsDevice::Instance();
    auto* pContext = device.GetContextManager()->GetGraphicsContext();
    m_executedPassNames.clear();

    for (Pass& pass : m_passes)
    {
        m_executedPassNames.push_back(pass.pName);
        // 宣言した資源を、パスの前に必要な状態にしておく
        for (uint32_t useIndex = pass.firstUse; useIndex < pass.firstUse + pass.useCount; ++useIndex)
        {
            const ResourceUse& use = m_resourceUses[useIndex];
            if (use.pResource)
            {
                pContext->TransitionResource(use.pResource, use.state);
            }
        }
        pContext->FlushResourceBarriers();

        if (pass.profiling == Profiling::CpuAndGpu)
        {
            PROFILE_CPU_SCOPE(pass.pName);
            PROFILE_GPU_SCOPE(device.GetCmdList(), pass.pName);
            pass.execute();
        }
        else
        {
            pass.execute();
        }
    }
    m_passes.clear();
    m_resourceUses.clear();
}
