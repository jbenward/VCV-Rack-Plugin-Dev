// Step 1 prototype: a module with a user-resizable panel and fixed 4 in / 4 out jacks.
// Inputs are passed straight to outputs for now; the inner rack comes in later steps.
#include "plugin.hpp"

static const int NUM_IO = 4;
static const float MIN_HP = 6.f;
static const float MAX_HP = 40.f;

struct Container : Module {
	enum ParamId { PARAMS_LEN };
	enum InputId { ENUMS(IN, NUM_IO), INPUTS_LEN };
	enum OutputId { ENUMS(OUT, NUM_IO), OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	// Panel width in HP; persisted in the patch.
	float widthHP = 10.f;

	Container() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int i = 0; i < NUM_IO; i++) {
			configInput(IN + i, string::f("Input %d", i + 1));
			configOutput(OUT + i, string::f("Output %d", i + 1));
		}
	}

	void process(const ProcessArgs& args) override {
		for (int i = 0; i < NUM_IO; i++) {
			int channels = inputs[IN + i].getChannels();
			outputs[OUT + i].setChannels(channels);
			for (int c = 0; c < channels; c++)
				outputs[OUT + i].setVoltage(inputs[IN + i].getVoltage(c), c);
		}
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "widthHP", json_real(widthHP));
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* w = json_object_get(rootJ, "widthHP");
		if (w)
			widthHP = clamp((float) json_number_value(w), MIN_HP, MAX_HP);
	}
};

struct ResizeHandle : OpaqueWidget {
	Container* module = nullptr;
	ModuleWidget* mw = nullptr;
	float dragX = 0.f;
	float startWidth = 0.f;

	ResizeHandle() { box.size = Vec(8.f, RACK_GRID_HEIGHT); }

	void onDragStart(const DragStartEvent& e) override {
		if (e.button != GLFW_MOUSE_BUTTON_LEFT)
			return;
		dragX = APP->scene->rack->getMousePos().x;
		startWidth = mw->box.size.x;
	}

	void onDragMove(const DragMoveEvent& e) override {
		if (!module)
			return;
		float newX = APP->scene->rack->getMousePos().x;
		float w = startWidth + (newX - dragX);
		float hp = clamp(std::round(w / RACK_GRID_WIDTH), MIN_HP, MAX_HP);
		module->widthHP = hp;
	}

	void draw(const DrawArgs& args) override {
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 3.f, 0.f, 2.f, box.size.y);
		nvgFillColor(args.vg, nvgRGBAf(1.f, 1.f, 1.f, 0.25f));
		nvgFill(args.vg);
	}
};

struct ContainerWidget : ModuleWidget {
	PortWidget* ins[NUM_IO];
	PortWidget* outs[NUM_IO];
	ResizeHandle* handle;

	ContainerWidget(Container* module) {
		setModule(module);
		box.size = Vec(10.f * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

		for (int i = 0; i < NUM_IO; i++) {
			ins[i] = createInputCentered<PJ301MPort>(Vec(), module, Container::IN + i);
			outs[i] = createOutputCentered<PJ301MPort>(Vec(), module, Container::OUT + i);
			addInput(ins[i]);
			addOutput(outs[i]);
		}

		handle = new ResizeHandle;
		handle->module = module;
		handle->mw = this;
		addChild(handle);
		layout();
	}

	void layout() {
		for (int i = 0; i < NUM_IO; i++) {
			float y = 80.f + i * 50.f;
			ins[i]->box.pos = Vec(24.f, y).minus(ins[i]->box.size.div(2.f));
			outs[i]->box.pos = Vec(box.size.x - 24.f, y).minus(outs[i]->box.size.div(2.f));
		}
		handle->box.pos = Vec(box.size.x - handle->box.size.x, 0.f);
	}

	void step() override {
		Container* m = dynamic_cast<Container*>(module);
		float targetW = (m ? m->widthHP : 10.f) * RACK_GRID_WIDTH;
		if (box.size.x != targetW) {
			box.size.x = targetW;
			layout();
		}
		ModuleWidget::step();
	}

	void draw(const DrawArgs& args) override {
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 0.f, 0.f, box.size.x, box.size.y);
		nvgFillColor(args.vg, nvgRGB(0x2a, 0x2d, 0x33));
		nvgFill(args.vg);
		ModuleWidget::draw(args);
	}
};

Model* modelContainer = createModel<Container, ContainerWidget>("Container");
