#include "AraPlugin.h"

const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<MeluadyneController>();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MeluadyneAraProcessor(); }
