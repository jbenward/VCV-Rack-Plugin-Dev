#include "NestSandbox.hpp"

Plugin* pluginInstance;

void init(Plugin* p) {
	pluginInstance = p;
	p->addModel(modelContainer);
	p->addModel(modelBridge);
	p->addModel(modelInnerGain);
}
