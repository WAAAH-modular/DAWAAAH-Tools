#include "plugin.hpp"
Plugin* pluginInstance;
void init (Plugin* p)
{
    pluginInstance = p;
    for (auto* m : { modelRadar, modelOrbit, modelBounce, modelArp, modelScope, modelAutotune, modelComb, modelVocoder, modelRetrig })
        p->addModel (m);
}
