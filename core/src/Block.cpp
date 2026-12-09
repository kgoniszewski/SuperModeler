// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Block.h"

namespace sm
{

const char* toString(BlockCategory category) noexcept
{
    switch (category)
    {
    case BlockCategory::Utility: return "Utility";
    case BlockCategory::Dynamics: return "Dynamics";
    case BlockCategory::Drive: return "Drive";
    case BlockCategory::Amp: return "Amp";
    case BlockCategory::Cab: return "Cab";
    case BlockCategory::Eq: return "EQ";
    case BlockCategory::Modulation: return "Modulation";
    case BlockCategory::Delay: return "Delay";
    case BlockCategory::Reverb: return "Reverb";
    }
    return "";
}

int BlockInfo::indexOf(const std::string& parameterId) const noexcept
{
    for (size_t i = 0; i < parameters.size(); ++i)
        if (parameters[i].id == parameterId)
            return static_cast<int>(i);
    return -1;
}

ParameterStore::ParameterStore(const std::vector<ParameterSpec>& specs) : values(specs.size())
{
    for (size_t i = 0; i < specs.size(); ++i)
        values[i].store(specs[i].defaultValue, std::memory_order_relaxed);
}

Block::Block(BlockInfo blockInfo, std::shared_ptr<ParameterStore> store)
    : info(std::move(blockInfo)),
      values(store && store->size() == info.parameters.size() ? std::move(store)
                                                              : std::make_shared<ParameterStore>(info.parameters))
{
}

void Block::setParameter(int index, float value) noexcept
{
    if (index < 0 || index >= getNumParameters())
        return;
    const auto i = static_cast<size_t>(index);
    values->set(i, info.parameters[i].clamp(value));
}

float Block::getParameter(int index) const noexcept
{
    if (index < 0 || index >= getNumParameters())
        return 0.0f;
    return param(index);
}

void Block::setParameter(const std::string& parameterId, float value) noexcept
{
    setParameter(info.indexOf(parameterId), value);
}

} // namespace sm
