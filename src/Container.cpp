// Container prototype: resizable panel, configurable number of inputs/outputs with editable labels.
// Inputs are passed straight to outputs (same index) for now; the inner rack comes in later steps.
#include "plugin.hpp"

static const int MAX_IO = 8;
static const int MAX_LABEL_LEN = 8;
static const float MIN_HP_ABS = 6.f;
static const float MAX_HP = 40.f;
static const float CELL_MIN_PX = 32.f;  // minimum horizontal room per jack (auto-width)
static const float IN_ROW_Y = 335.f;    // centre of the input jack row (very bottom)
static const float OUT_ROW_Y = 270.f;   // centre of the output jack row (one row above)
static const float LABEL_H = 14.f;
static const float JACK_R = 13.f;

struct Container : Module {
	enum ParamId { PARAMS_LEN };
	enum InputId { ENUMS(IN, MAX_IO), INPUTS_LEN };
	enum OutputId { ENUMS(OUT, MAX_IO), OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	float widthHP = 10.f;
	int numIn = 4;
	int numOut = 4;
	std::string inLabels[MAX_IO];
	std::string outLabels[MAX_IO];

	Container() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int i = 0; i < MAX_IO; i++) {
			inLabels[i] = string::f("IN%d", i + 1);
			outLabels[i] = string::f("OUT%d", i + 1);
			configInput(IN + i, string::f("Input %d", i + 1));
			configOutput(OUT + i, string::f("Output %d", i + 1));
		}
	}

	// Smallest panel width (HP) that keeps the jacks from stacking up.
	float minHP() const {
		int n = std::max(numIn, numOut);
		float hp = std::ceil(n * CELL_MIN_PX / RACK_GRID_WIDTH);
		return clamp(std::max(hp, MIN_HP_ABS), MIN_HP_ABS, MAX_HP);
	}

	void setCounts(int in, int out) {
		numIn = clamp(in, 0, MAX_IO);
		numOut = clamp(out, 1, MAX_IO);
		widthHP = std::max(widthHP, minHP());  // auto-widen
	}

	void process(const ProcessArgs& args) override {
		for (int i = 0; i < MAX_IO; i++) {
			if (i >= numOut) {
				outputs[OUT + i].setChannels(0);
				continue;
			}
			int channels = (i < numIn) ? inputs[IN + i].getChannels() : 0;
			outputs[OUT + i].setChannels(channels);
			for (int c = 0; c < channels; c++)
				outputs[OUT + i].setVoltage(inputs[IN + i].getVoltage(c), c);
		}
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_object_set_new(rootJ, "widthHP", json_real(widthHP));
		json_object_set_new(rootJ, "numIn", json_integer(numIn));
		json_object_set_new(rootJ, "numOut", json_integer(numOut));
		json_t* inJ = json_array();
		json_t* outJ = json_array();
		for (int i = 0; i < MAX_IO; i++) {
			json_array_append_new(inJ, json_string(inLabels[i].c_str()));
			json_array_append_new(outJ, json_string(outLabels[i].c_str()));
		}
		json_object_set_new(rootJ, "inLabels", inJ);
		json_object_set_new(rootJ, "outLabels", outJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* j;
		if ((j = json_object_get(rootJ, "numIn")))
			numIn = clamp((int) json_integer_value(j), 0, MAX_IO);
		if ((j = json_object_get(rootJ, "numOut")))
			numOut = clamp((int) json_integer_value(j), 1, MAX_IO);
		for (int i = 0; i < MAX_IO; i++) {
			json_t* a = json_object_get(rootJ, "inLabels");
			if (a && json_is_string(json_array_get(a, i)))
				inLabels[i] = json_string_value(json_array_get(a, i));
			json_t* b = json_object_get(rootJ, "outLabels");
			if (b && json_is_string(json_array_get(b, i)))
				outLabels[i] = json_string_value(json_array_get(b, i));
		}
		if ((j = json_object_get(rootJ, "widthHP")))
			widthHP = clamp((float) json_number_value(j), minHP(), MAX_HP);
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
		float w = startWidth + (APP->scene->rack->getMousePos().x - dragX);
		module->widthHP = clamp(std::round(w / RACK_GRID_WIDTH), module->minHP(), MAX_HP);
	}

	void draw(const DrawArgs& args) override {
		nvgBeginPath(args.vg);
		nvgRect(args.vg, 3.f, 0.f, 2.f, box.size.y);
		nvgFillColor(args.vg, nvgRGBAf(0.f, 0.f, 0.f, 0.25f));
		nvgFill(args.vg);
	}
};

// Text field shown inside the context menu for editing one jack label.
struct LabelField : ui::TextField {
	std::string* target;
	LabelField(std::string* t) : target(t) {
		box.size.x = 120.f;
		text = *t;
	}
	void onChange(const ChangeEvent& e) override {
		if (text.size() > (size_t) MAX_LABEL_LEN)
			text.resize(MAX_LABEL_LEN);
		*target = text;
	}
};

struct ContainerWidget : ModuleWidget {
	PortWidget* ins[MAX_IO];
	PortWidget* outs[MAX_IO];
	ResizeHandle* handle;

	ContainerWidget(Container* module) {
		setModule(module);
		box.size = Vec(10.f * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
		for (int i = 0; i < MAX_IO; i++) {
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

	int numIn() {
		Container* m = dynamic_cast<Container*>(module);
		return m ? m->numIn : 4;
	}
	int numOut() {
		Container* m = dynamic_cast<Container*>(module);
		return m ? m->numOut : 4;
	}

	// Jacks are spread evenly across the width, each row centred.
	static float jackX(int i, int n, float width) {
		return width * (i + 0.5f) / n;
	}

	void layout() {
		int nIn = numIn(), nOut = numOut();
		for (int i = 0; i < MAX_IO; i++) {
			bool showIn = i < nIn, showOut = i < nOut;
			if (!showIn && ins[i]->isVisible())
				APP->scene->rack->clearCablesOnPort(ins[i]);
			if (!showOut && outs[i]->isVisible())
				APP->scene->rack->clearCablesOnPort(outs[i]);
			ins[i]->setVisible(showIn);
			outs[i]->setVisible(showOut);
			if (showIn)
				ins[i]->box.pos = Vec(jackX(i, nIn, box.size.x), IN_ROW_Y).minus(ins[i]->box.size.div(2.f));
			if (showOut)
				outs[i]->box.pos = Vec(jackX(i, nOut, box.size.x), OUT_ROW_Y).minus(outs[i]->box.size.div(2.f));
		}
		handle->box.pos = Vec(box.size.x - handle->box.size.x, 0.f);
	}

	void step() override {
		Container* m = dynamic_cast<Container*>(module);
		float targetW = (m ? m->widthHP : 10.f) * RACK_GRID_WIDTH;
		int sig = numIn() * 100 + numOut();
		if (box.size.x != targetW || sig != lastSig) {
			box.size.x = targetW;
			lastSig = sig;
			layout();
		}
		ModuleWidget::step();
	}
	int lastSig = -1;

	void drawLabel(NVGcontext* vg, const std::string& s, float cx, float cy, NVGcolor col) {
		std::shared_ptr<Font> font = APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
		if (!font)
			return;
		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, 11.f);
		nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
		nvgFillColor(vg, col);
		nvgText(vg, cx, cy, s.c_str(), NULL);
	}

	void draw(const DrawArgs& args) override {
		NVGcontext* vg = args.vg;
		nvgBeginPath(vg);
		nvgRect(vg, 0.f, 0.f, box.size.x, box.size.y);
		nvgFillColor(vg, nvgRGB(0xc8, 0xc8, 0xc8));
		nvgFill(vg);

		Container* m = dynamic_cast<Container*>(module);
		int nIn = numIn(), nOut = numOut();
		float cellOut = box.size.x / nOut;
		float cellIn = nIn > 0 ? box.size.x / nIn : 0.f;
		float halfOut = std::min(cellOut, 44.f) / 2.f;
		for (int i = 0; i < nOut; i++) {
			float x = jackX(i, nOut, box.size.x);
			// Black square around label + jack, white label text.
			nvgBeginPath(vg);
			nvgRect(vg, x - halfOut + 1.f, OUT_ROW_Y - JACK_R - LABEL_H - 2.f, 2.f * halfOut - 2.f, JACK_R * 2.f + LABEL_H + 6.f);
			nvgFillColor(vg, nvgRGB(0, 0, 0));
			nvgFill(vg);
			drawLabel(vg, m ? m->outLabels[i] : string::f("OUT%d", i + 1), x, OUT_ROW_Y - JACK_R - LABEL_H / 2.f, nvgRGB(255, 255, 255));
		}
		(void) cellIn;
		for (int i = 0; i < nIn; i++) {
			float x = jackX(i, nIn, box.size.x);
			drawLabel(vg, m ? m->inLabels[i] : string::f("IN%d", i + 1), x, IN_ROW_Y - JACK_R - LABEL_H / 2.f, nvgRGB(0, 0, 0));
		}
		ModuleWidget::draw(args);
	}

	void appendContextMenu(Menu* menu) override {
		Container* m = dynamic_cast<Container*>(module);
		if (!m)
			return;
		menu->addChild(new MenuSeparator);

		menu->addChild(createSubmenuItem("Inputs", string::f("%d", m->numIn), [=](Menu* sub) {
			for (int n = 0; n <= MAX_IO; n++)
				sub->addChild(createCheckMenuItem(string::f("%d", n), "",
					[=]() { return m->numIn == n; },
					[=]() { m->setCounts(n, m->numOut); }));
		}));
		menu->addChild(createSubmenuItem("Outputs", string::f("%d", m->numOut), [=](Menu* sub) {
			for (int n = 1; n <= MAX_IO; n++)
				sub->addChild(createCheckMenuItem(string::f("%d", n), "",
					[=]() { return m->numOut == n; },
					[=]() { m->setCounts(m->numIn, n); }));
		}));
		menu->addChild(createSubmenuItem("Input labels", "", [=](Menu* sub) {
			for (int i = 0; i < m->numIn; i++) {
				sub->addChild(createMenuLabel(string::f("Input %d", i + 1)));
				sub->addChild(new LabelField(&m->inLabels[i]));
			}
		}));
		menu->addChild(createSubmenuItem("Output labels", "", [=](Menu* sub) {
			for (int i = 0; i < m->numOut; i++) {
				sub->addChild(createMenuLabel(string::f("Output %d", i + 1)));
				sub->addChild(new LabelField(&m->outLabels[i]));
			}
		}));
	}
};

Model* modelContainer = createModel<Container, ContainerWidget>("Container");
