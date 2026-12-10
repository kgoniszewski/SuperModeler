// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/AmpModels.h"

#include "sm/amp/AmpDesigns.h"

namespace sm::blocks
{

const std::vector<AmpModel>& ampModels()
{
    static const std::vector<AmpModel> models{
        {{"amp.us_clean_twin",
          "US Clean Twin",
          BlockCategory::Amp,
          false,
          {ParameterSpec::knob("volume", "Volume", 4.0f), ParameterSpec::knob("treble", "Treble", 6.0f),
           ParameterSpec::knob("middle", "Middle", 5.0f), ParameterSpec::knob("bass", "Bass", 4.0f),
           ParameterSpec::toggle("bright", "Bright", false)}},
         amp::designs::usCleanTwin(), 19.7},
        {{"amp.us_tweed_bass",
          "US Tweed Bass",
          BlockCategory::Amp,
          false,
          {ParameterSpec::knob("volume", "Volume", 3.5f), ParameterSpec::knob("treble", "Treble", 6.0f),
           ParameterSpec::knob("middle", "Middle", 5.0f), ParameterSpec::knob("bass", "Bass", 5.0f),
           ParameterSpec::knob("presence", "Presence", 5.0f)}},
         amp::designs::usTweedBass(), 1.4},
        {{"amp.brit_top_boost",
          "Brit Top Boost",
          BlockCategory::Amp,
          false,
          {ParameterSpec::knob("volume", "Volume", 3.0f), ParameterSpec::knob("treble", "Treble", 6.0f),
           ParameterSpec::knob("bass", "Bass", 5.0f), ParameterSpec::knob("cut", "Cut", 3.0f)}},
         amp::designs::britTopBoost(), -4.0},
        {{"amp.brit_800",
          "Brit 800",
          BlockCategory::Amp,
          false,
          {ParameterSpec::knob("gain", "Gain", 6.0f), ParameterSpec::knob("treble", "Treble", 6.0f),
           ParameterSpec::knob("middle", "Middle", 5.0f), ParameterSpec::knob("bass", "Bass", 5.0f),
           ParameterSpec::knob("presence", "Presence", 5.0f), ParameterSpec::knob("master", "Master", 5.0f)}},
         amp::designs::brit800(), -0.7},
        {{"amp.cali_recto_modern",
          "Cali Recto Modern",
          BlockCategory::Amp,
          false,
          {ParameterSpec::knob("gain", "Gain", 6.0f), ParameterSpec::knob("treble", "Treble", 6.0f),
           ParameterSpec::knob("middle", "Middle", 4.0f), ParameterSpec::knob("bass", "Bass", 6.0f),
           ParameterSpec::knob("presence", "Presence", 5.0f), ParameterSpec::knob("master", "Master", 4.0f),
           ParameterSpec::toggle("tube_rectifier", "Tube Rectifier", false)}},
         amp::designs::caliRectoModern(), 0.5},
    };
    return models;
}

const AmpModel* findAmpModel(std::string_view typeId)
{
    for (const auto& m : ampModels())
        if (m.info.typeId == typeId)
            return &m;
    return nullptr;
}

} // namespace sm::blocks
