// Hidden helper modules that live inside the main engine on behalf of a Container.
// They are never shown in the module browser (Model::hidden) and are never given a widget.
#include "NestSandbox.hpp"

// Carries signals between a Container's panel jacks and the inner modules.
// Container writes bridge outputs (-> inner inputs) and reads bridge inputs (<- inner outputs).
struct Bridge : Module {
	Bridge() {
		config(0, BRIDGE_PORTS, BRIDGE_PORTS, 0);
	}
	void process(const ProcessArgs& args) override {}
};

// Minimal test module: out = in * gain * (cv connected ? cv / 10 : 1).
struct InnerGain : Module {
	enum ParamId { GAIN_PARAM, PARAMS_LEN };
	enum InputId { IN_INPUT, CV_INPUT, INPUTS_LEN };
	enum OutputId { OUT_OUTPUT, OUTPUTS_LEN };

	InnerGain() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, 0);
		configParam(GAIN_PARAM, 0.f, 1.f, 1.f, "Gain");
		configInput(IN_INPUT, "Audio");
		configInput(CV_INPUT, "CV");
		configOutput(OUT_OUTPUT, "Audio");
	}
	void process(const ProcessArgs& args) override {
		int channels = std::max(1, inputs[IN_INPUT].getChannels());
		float g = params[GAIN_PARAM].getValue();
		outputs[OUT_OUTPUT].setChannels(channels);
		for (int c = 0; c < channels; c++) {
			float cv = inputs[CV_INPUT].isConnected() ? inputs[CV_INPUT].getPolyVoltage(c) / 10.f : 1.f;
			outputs[OUT_OUTPUT].setVoltage(inputs[IN_INPUT].getVoltage(c) * g * cv, c);
		}
	}
};

// Never instantiated as a widget; Model needs a widget type though.
struct HiddenWidget : ModuleWidget {
	HiddenWidget(Module* module) {
		setModule(module);
		box.size = Vec(3 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
	}
};

Model* makeHidden(Model* m) {
	m->hidden = true;
	return m;
}

Model* modelBridge = makeHidden(createModel<Bridge, HiddenWidget>("Bridge"));
Model* modelInnerGain = makeHidden(createModel<InnerGain, HiddenWidget>("InnerGain"));
