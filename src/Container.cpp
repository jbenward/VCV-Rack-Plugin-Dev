// Container prototype: resizable panel, patch-name box, configurable inputs and outputs with editable labels, and up to 30 labelled knobs (5 wide x 6 tall).
// Inputs are passed straight to outputs (same index) for now; the inner rack comes in later steps.
#include "NestSandbox.hpp"
#include <plugin.hpp>  // explicit: declares plugin::getPlugin()

static const int MAX_IO = 8;
static const int MAX_KNOBS = 30;
static const int KNOB_COLS = 5;
static const int MAX_LABEL_LEN = 8;
static const int NAME_LINES = 2;
static const int NAME_LINE_LEN = 18;
static const float MIN_HP_ABS = 6.f;
static const float MAX_HP = 40.f;
static const float CELL_MIN_PX = 32.f;  // minimum horizontal room per jack/knob (auto-width)
static const float EDGE_PAD = 14.f;     // extra padding left/right of the outermost jacks and knobs
static const float NAME_Y = 6.f;
static const float NAME_H = 30.f;
static const float IN_ROW_Y = 314.f;    // input jack row (below the knobs, above the outputs)
static const float KNOB_LABEL_Y0 = 42.f;
static const float KNOB_Y0 = 64.f;
static const float KNOB_PITCH = 42.f;
static const float OUT_ROW_Y = 360.f;   // output jack row (bottom)
static const float LABEL_H = 14.f;
static const float JACK_R = 13.f;

struct Container : Module {
	enum ParamId { ENUMS(KNOB, MAX_KNOBS), PARAMS_LEN };
	enum InputId { ENUMS(IN, MAX_IO), INPUTS_LEN };
	enum OutputId { ENUMS(OUT, MAX_IO), OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	float widthHP = 11.f;
	int numIn = 4;
	int numOut = 4;
	int numKnobs = 5;
	std::string patchName = "PATCH 00";
	std::string inLabels[MAX_IO];
	std::string outLabels[MAX_IO];
	std::string knobLabels[MAX_KNOBS];
	bool knobBipolar[MAX_KNOBS];

	// ---- Inner (hidden) modules living in the main engine ----
	enum InnerType { INNER_NONE, INNER_GAIN, INNER_FUND_VCO, INNER_LEN };
	int innerType = INNER_NONE;       // what the user selected (saved)
	int builtType = INNER_NONE;       // what is currently built in the engine
	json_t* innerStateJ = nullptr;    // saved inner module state, applied on build
	std::atomic<bool> ready{false};   // inner modules + cables exist; safe for process()
	int64_t bridgeId = -1, innerId = -1;
	std::vector<int64_t> cableIds;    // inner output -> bridge cables (always present)
	int64_t inCableIds[MAX_IO];       // bridge -> inner input cables, only while the panel jack is patched
	Module* bridge = nullptr;
	Module* inner = nullptr;
	std::vector<int> mappedParams;    // inner param index for knob k
	int innerIns = 0, innerOuts = 0;
	std::string innerInfo;            // human readable mapping, shown in the context menu

	~Container() {
		destroyInner();
		if (innerStateJ)
			json_decref(innerStateJ);
	}

	// Remove inner modules and cables from the engine (UI thread). Safe if the engine already dropped them.
	void destroyInner() {
		ready = false;
		if (!APP || !APP->engine)
			return;
		for (int64_t& id : inCableIds) {
			engine::Cable* c = id >= 0 ? APP->engine->getCable(id) : nullptr;
			if (c) {
				APP->engine->removeCable(c);
				delete c;
			}
			id = -1;
		}
		for (int64_t id : cableIds) {
			engine::Cable* c = APP->engine->getCable(id);
			if (c) {
				APP->engine->removeCable(c);
				delete c;
			}
		}
		cableIds.clear();
		for (int64_t* idp : {&innerId, &bridgeId}) {
			if (*idp >= 0) {
				Module* m = APP->engine->getModule(*idp);
				if (m) {
					APP->engine->removeModule(m);
					delete m;
				}
				*idp = -1;
			}
		}
		bridge = inner = nullptr;
		builtType = INNER_NONE;
		mappedParams.clear();
		innerIns = innerOuts = 0;
		innerInfo.clear();
	}

	// Build the inner modules for innerType (UI thread, after this module is in the engine).
	void buildInner() {
		destroyInner();
		if (innerType == INNER_NONE)
			return;
		Model* im = nullptr;
		if (innerType == INNER_GAIN)
			im = modelInnerGain;
		else if (innerType == INNER_FUND_VCO) {
			plugin::Plugin* fp = plugin::getPlugin("Fundamental");
			im = fp ? fp->getModel("VCO") : nullptr;
		}
		if (!im) {
			WARN("Container %lld: inner model not available (is Fundamental installed?)", (long long) id);
			innerInfo = "Inner module not available";
			builtType = innerType;
			return;
		}
		Module* b = modelBridge->createModule();
		Module* m = im->createModule();
		if (innerStateJ)
			m->fromJson(innerStateJ);
		APP->engine->addModule(b);
		APP->engine->addModule(m);
		bridgeId = b->id;
		innerId = m->id;

		innerIns = std::min((int) m->inputs.size(), std::min(MAX_IO, BRIDGE_PORTS));
		innerOuts = std::min((int) m->outputs.size(), std::min(MAX_IO, BRIDGE_PORTS));
		innerInfo = im->plugin->slug + " / " + im->slug + "\n";
		for (int i = 0; i < innerIns; i++)
			innerInfo += string::f("In %d -> %s\n", i + 1, m->inputInfos[i] ? m->inputInfos[i]->name.c_str() : "?");
		for (int j = 0; j < innerOuts; j++) {
			engine::Cable* c = new engine::Cable;
			c->outputModule = m; c->outputId = j;
			c->inputModule = b; c->inputId = j;
			APP->engine->addCable(c);
			cableIds.push_back(c->id);
			innerInfo += string::f("Out %d <- %s\n", j + 1, m->outputInfos[j] ? m->outputInfos[j]->name.c_str() : "?");
		}
		mappedParams.clear();
		for (int p = 0; p < (int) m->params.size() && (int) mappedParams.size() < MAX_KNOBS; p++) {
			ParamQuantity* pq = m->paramQuantities[p];
			if (!pq || pq->snapEnabled)
				continue;
			innerInfo += string::f("Knob %d -> %s\n", (int) mappedParams.size() + 1, pq->name.c_str());
			mappedParams.push_back(p);
		}
		bridge = b;
		inner = m;
		builtType = innerType;
		ready = true;
		syncInputCables();
		INFO("Container %lld: built inner %s (%d in, %d out, %d knobs); engine modules = %d",
			(long long) id, im->slug.c_str(), innerIns, innerOuts, (int) mappedParams.size(),
			(int) APP->engine->getNumModules());
	}

	// Wire a bridge->inner cable only while the matching panel input jack has a cable, so inner modules
	// see unpatched inputs as unpatched (normalling, "isConnected" checks). UI thread.
	void syncInputCables() {
		if (!ready)
			return;
		for (int i = 0; i < innerIns; i++) {
			bool want = i < numIn && inputs[IN + i].isConnected();
			bool have = inCableIds[i] >= 0;
			if (want && !have) {
				engine::Cable* c = new engine::Cable;
				c->outputModule = bridge; c->outputId = i;
				c->inputModule = inner; c->inputId = i;
				APP->engine->addCable(c);
				inCableIds[i] = c->id;
			}
			else if (!want && have) {
				engine::Cable* c = APP->engine->getCable(inCableIds[i]);
				if (c) {
					APP->engine->removeCable(c);
					delete c;
				}
				inCableIds[i] = -1;
			}
		}
	}

	Container() {
		for (int64_t& id : inCableIds)
			id = -1;
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int i = 0; i < MAX_IO; i++) {
			inLabels[i] = string::f("IN%d", i + 1);
			outLabels[i] = string::f("OUT%d", i + 1);
			configInput(IN + i, string::f("Input %d", i + 1));
			configOutput(OUT + i, string::f("Output %d", i + 1));
		}
		for (int i = 0; i < MAX_KNOBS; i++) {
			knobLabels[i] = string::f("K%d", i + 1);
			knobBipolar[i] = false;
			configParam(KNOB + i, 0.f, 1.f, 0.f, string::f("Knob %d", i + 1));
		}
	}

	// Bipolar knobs go -1..+1 with the detent (default) at centre;
	// unipolar knobs go 0..1 with the detent fully counter-clockwise.
	void setKnobBipolar(int i, bool bipolar, bool keepPosition = false) {
		float v = params[KNOB + i].getValue();
		if (keepPosition && bipolar != knobBipolar[i])
			v = bipolar ? (2.f * v - 1.f) : (0.5f * (v + 1.f));  // same visual position in the new range
		params[KNOB + i].setValue(v);
		knobBipolar[i] = bipolar;
		ParamQuantity* pq = paramQuantities[KNOB + i];
		pq->minValue = bipolar ? -1.f : 0.f;
		pq->maxValue = 1.f;
		pq->defaultValue = 0.f;
		params[KNOB + i].setValue(clamp(params[KNOB + i].getValue(), pq->minValue, pq->maxValue));
	}

	// Smallest panel width (HP) that keeps the jacks and knobs from stacking up.
	float minHP() const {
		int n = std::max(numIn, numOut);
		n = std::max(n, std::min(numKnobs, KNOB_COLS));
		float px = n * CELL_MIN_PX + 2.f * EDGE_PAD;
		float hp = std::ceil(px / RACK_GRID_WIDTH);
		return clamp(std::max(hp, MIN_HP_ABS), MIN_HP_ABS, MAX_HP);
	}

	void autoWiden() { widthHP = std::max(widthHP, minHP()); }

	void process(const ProcessArgs& args) override {
		if (ready) {
			// Panel inputs -> bridge outputs -> (engine cables) -> inner inputs
			for (int i = 0; i < innerIns; i++) {
				if (i < numIn) {
					int ch = inputs[IN + i].getChannels();
					bridge->outputs[i].setChannels(ch);
					for (int c = 0; c < ch; c++)
						bridge->outputs[i].setVoltage(inputs[IN + i].getVoltage(c), c);
				}
				else {
					bridge->outputs[i].setChannels(0);
				}
			}
			// Knobs -> inner params, scaled to each inner param's own range
			for (int k = 0; k < numKnobs && k < (int) mappedParams.size(); k++) {
				ParamQuantity* pq = inner->paramQuantities[mappedParams[k]];
				float v = params[KNOB + k].getValue();
				float t = knobBipolar[k] ? (v + 1.f) * 0.5f : v;
				inner->params[mappedParams[k]].setValue(pq->getMinValue() + t * (pq->getMaxValue() - pq->getMinValue()));
			}
			// inner outputs -> (engine cables) -> bridge inputs -> panel outputs
			for (int i = 0; i < MAX_IO; i++) {
				if (i >= numOut || i >= innerOuts) {
					outputs[OUT + i].setChannels(0);
					continue;
				}
				int ch = bridge->inputs[i].getChannels();
				outputs[OUT + i].setChannels(ch);
				for (int c = 0; c < ch; c++)
					outputs[OUT + i].setVoltage(bridge->inputs[i].getVoltage(c), c);
			}
			return;
		}
		// No inner module: plain passthrough.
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
		json_object_set_new(rootJ, "numKnobs", json_integer(numKnobs));
		json_object_set_new(rootJ, "patchName", json_string(patchName.c_str()));
		json_object_set_new(rootJ, "innerType", json_integer(innerType));
		if (ready && inner)
			json_object_set_new(rootJ, "innerState", inner->toJson());
		else if (innerStateJ)
			json_object_set_new(rootJ, "innerState", json_incref(innerStateJ));
		json_t* inJ = json_array();
		json_t* outJ = json_array();
		for (int i = 0; i < MAX_IO; i++) {
			json_array_append_new(inJ, json_string(inLabels[i].c_str()));
			json_array_append_new(outJ, json_string(outLabels[i].c_str()));
		}
		json_object_set_new(rootJ, "inLabels", inJ);
		json_object_set_new(rootJ, "outLabels", outJ);
		json_t* kJ = json_array();
		json_t* kbJ = json_array();
		for (int i = 0; i < MAX_KNOBS; i++) {
			json_array_append_new(kJ, json_string(knobLabels[i].c_str()));
			json_array_append_new(kbJ, json_boolean(knobBipolar[i]));
		}
		json_object_set_new(rootJ, "knobLabels", kJ);
		json_object_set_new(rootJ, "knobBipolar", kbJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		json_t* j;
		if ((j = json_object_get(rootJ, "numIn")))
			numIn = clamp((int) json_integer_value(j), 0, MAX_IO);
		if ((j = json_object_get(rootJ, "numOut")))
			numOut = clamp((int) json_integer_value(j), 1, MAX_IO);
		if ((j = json_object_get(rootJ, "numKnobs")))
			numKnobs = clamp((int) json_integer_value(j), 0, MAX_KNOBS);
		if ((j = json_object_get(rootJ, "patchName")) && json_is_string(j))
			patchName = json_string_value(j);
		if ((j = json_object_get(rootJ, "innerType")))
			innerType = clamp((int) json_integer_value(j), 0, (int) INNER_LEN - 1);
		if ((j = json_object_get(rootJ, "innerState"))) {
			if (innerStateJ)
				json_decref(innerStateJ);
			innerStateJ = json_incref(j);
		}
		json_t* a = json_object_get(rootJ, "inLabels");
		json_t* b = json_object_get(rootJ, "outLabels");
		for (int i = 0; i < MAX_IO; i++) {
			if (a && json_is_string(json_array_get(a, i)))
				inLabels[i] = json_string_value(json_array_get(a, i));
			if (b && json_is_string(json_array_get(b, i)))
				outLabels[i] = json_string_value(json_array_get(b, i));
		}
		json_t* k = json_object_get(rootJ, "knobLabels");
		json_t* kb = json_object_get(rootJ, "knobBipolar");
		for (int i = 0; i < MAX_KNOBS; i++) {
			if (k && json_is_string(json_array_get(k, i)))
				knobLabels[i] = json_string_value(json_array_get(k, i));
			if (kb && json_is_boolean(json_array_get(kb, i)))
				setKnobBipolar(i, json_is_true(json_array_get(kb, i)));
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

// Single-line text field for editing one jack/knob label (context menu).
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

// Patch-name box across the top: 2 lines of up to 18 characters. Click to edit.
struct PatchNameField : app::LedDisplayTextField {
	Container* module = nullptr;

	PatchNameField() {
		multiline = true;
		color = nvgRGB(0, 0, 0);
		bgColor = nvgRGB(0xea, 0xea, 0xea);
		textOffset = Vec(4.f, 2.f);
	}

	static std::vector<std::string> splitLines(const std::string& t) {
		std::vector<std::string> out;
		size_t start = 0;
		while (true) {
			size_t nl = t.find('\n', start);
			if (nl == std::string::npos) {
				out.push_back(t.substr(start));
				break;
			}
			out.push_back(t.substr(start, nl - start));
			start = nl + 1;
		}
		return out;
	}

	std::shared_ptr<Font> getFont() {
		return APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
	}

	// Width of the first `n` characters of `line` at the name font size.
	float prefixWidth(NVGcontext* vg, const std::string& line, int n) {
		std::string sub = line.substr(0, n);
		return nvgTextBounds(vg, 0.f, 0.f, sub.c_str(), NULL, NULL);
	}

	float lineX0(NVGcontext* vg, const std::string& line) {
		return box.size.x / 2.f - prefixWidth(vg, line, (int) line.size()) / 2.f;
	}

	// Text is always drawn centred, in editing mode too; caret and selection are drawn here.
	void drawLayer(const DrawArgs& args, int layer) override {
		if (layer != 1)
			return;
		std::shared_ptr<Font> font = getFont();
		if (!font)
			return;
		NVGcontext* vg = args.vg;
		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, 12.f);
		nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
		std::vector<std::string> lines = splitLines(text);
		float lh = box.size.y / NAME_LINES;
		bool editing = APP->event->selectedWidget == this;
		int lineStart = 0;
		int selA = std::min(cursor, selection), selB = std::max(cursor, selection);
		for (size_t i = 0; i < lines.size() && i < (size_t) NAME_LINES; i++) {
			const std::string& l = lines[i];
			float x0 = lineX0(vg, l);
			float y = lh * (i + 0.5f);
			if (editing && selA != selB) {
				int a = clamp(selA - lineStart, 0, (int) l.size());
				int b = clamp(selB - lineStart, 0, (int) l.size());
				if (b > a) {
					nvgBeginPath(vg);
					nvgRect(vg, x0 + prefixWidth(vg, l, a), y - 7.f, prefixWidth(vg, l, b) - prefixWidth(vg, l, a), 14.f);
					nvgFillColor(vg, nvgRGBA(0x30, 0x60, 0xd0, 0x70));
					nvgFill(vg);
				}
			}
			nvgFillColor(vg, nvgRGB(0, 0, 0));
			nvgText(vg, x0, y, l.c_str(), NULL);
			if (editing && selA == selB && cursor >= lineStart && cursor <= lineStart + (int) l.size()) {
				float cx = x0 + prefixWidth(vg, l, cursor - lineStart);
				nvgBeginPath(vg);
				nvgRect(vg, cx, y - 7.f, 1.f, 14.f);
				nvgFillColor(vg, nvgRGB(0, 0, 0));
				nvgFill(vg);
			}
			lineStart += (int) l.size() + 1;
		}
	}

	// Map a mouse position to a text index, accounting for centring.
	int getTextPosition(math::Vec mousePos) override {
		std::shared_ptr<Font> font = getFont();
		std::vector<std::string> lines = splitLines(text);
		int lineCount = std::min((int) lines.size(), NAME_LINES);
		float lh = box.size.y / NAME_LINES;
		int row = clamp((int) (mousePos.y / lh), 0, lineCount - 1);
		int start = 0;
		for (int i = 0; i < row; i++)
			start += (int) lines[i].size() + 1;
		const std::string& l = lines[row];
		if (!font)
			return start;
		NVGcontext* vg = APP->window->vg;
		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, 12.f);
		float x0 = lineX0(vg, l);
		int best = 0;
		float bestD = 1e9f;
		for (int n = 0; n <= (int) l.size(); n++) {
			float d = std::fabs(mousePos.x - (x0 + prefixWidth(vg, l, n)));
			if (d < bestD) {
				bestD = d;
				best = n;
			}
		}
		return start + best;
	}

	void step() override {
		TextField::step();
		if (module && APP->event->selectedWidget != this && text != module->patchName)
			setText(module->patchName);
	}

	void onChange(const ChangeEvent& e) override {
		// Enforce 2 lines x 18 characters.
		std::vector<std::string> lines = string::split(text, "\n");
		std::string out;
		for (size_t i = 0; i < lines.size() && i < (size_t) NAME_LINES; i++) {
			std::string l = lines[i];
			if (l.size() > (size_t) NAME_LINE_LEN)
				l.resize(NAME_LINE_LEN);
			if (i > 0)
				out += "\n";
			out += l;
		}
		if (out != text) {
			text = out;
			cursor = selection = (int) text.size();
		}
		if (module)
			module->patchName = text;
	}
};

// Knob with right-click label + polarity editing.
struct ContainerKnob : RoundSmallBlackKnob {
	Container* c = nullptr;
	int k = 0;
	int lastBipolar = -1;

	// The cached knob image only redraws when the value changes; redraw when the range changes too.
	void step() override {
		if (c) {
			int b = c->knobBipolar[k] ? 1 : 0;
			if (b != lastBipolar) {
				lastBipolar = b;
				fb->setDirty();
			}
		}
		RoundSmallBlackKnob::step();
	}

	void appendContextMenu(Menu* menu) override {
		if (!c)
			return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Label"));
		menu->addChild(new LabelField(&c->knobLabels[k]));
		menu->addChild(createCheckMenuItem("Bipolar (centre detent, -1..+1)", "",
			[=]() { return c->knobBipolar[k]; },
			[=]() { c->setKnobBipolar(k, !c->knobBipolar[k], true); }));
	}
};

// Jack with right-click label editing.
struct ContainerPort : PJ301MPort {
	std::string* label = nullptr;
	void appendContextMenu(Menu* menu) override {
		if (!label)
			return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Label"));
		menu->addChild(new LabelField(label));
	}
};

struct ContainerWidget : ModuleWidget {
	PortWidget* ins[MAX_IO];
	PortWidget* outs[MAX_IO];
	ParamWidget* knobs[MAX_KNOBS];
	ResizeHandle* handle;
	PatchNameField* nameField;
	int lastSig = -1;

	ContainerWidget(Container* module) {
		setModule(module);
		box.size = Vec(11.f * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);
		for (int i = 0; i < MAX_IO; i++) {
			ContainerPort* ip = createInputCentered<ContainerPort>(Vec(), module, Container::IN + i);
			ContainerPort* op = createOutputCentered<ContainerPort>(Vec(), module, Container::OUT + i);
			if (module) {
				ip->label = &module->inLabels[i];
				op->label = &module->outLabels[i];
			}
			ins[i] = ip;
			outs[i] = op;
			addInput(ins[i]);
			addOutput(outs[i]);
		}
		for (int i = 0; i < MAX_KNOBS; i++) {
			ContainerKnob* kn = createParamCentered<ContainerKnob>(Vec(), module, Container::KNOB + i);
			kn->c = module;
			kn->k = i;
			knobs[i] = kn;
			addParam(knobs[i]);
		}
		nameField = new PatchNameField;
		nameField->module = module;
		nameField->setText(module ? module->patchName : "PATCH 00");
		addChild(nameField);

		handle = new ResizeHandle;
		handle->module = module;
		handle->mw = this;
		addChild(handle);
		layout();
	}

	Container* mod() { return dynamic_cast<Container*>(module); }
	int numIn() { Container* m = mod(); return m ? m->numIn : 4; }
	int numOut() { Container* m = mod(); return m ? m->numOut : 4; }
	int numKnobs() { Container* m = mod(); return m ? m->numKnobs : 5; }

	// Jacks share one column grid of max(nIn, nOut) slots so the rows stay aligned.
	// Equal parity: smaller row is centred. Different parity: smaller inputs shift one slot
	// right, smaller outputs shift one slot left (i.e. the half slot is rounded away/toward).
	float slotX(int slot, int slots) {
		float usable = box.size.x - 2.f * EDGE_PAD;
		return EDGE_PAD + usable * (slot + 0.5f) / slots;
	}
	int inOffset(int nIn, int nOut) {
		int n = std::max(nIn, nOut);
		return (n - nIn + 1) / 2;  // rounds up: shifts right when parity differs
	}
	int outOffset(int nIn, int nOut) {
		int n = std::max(nIn, nOut);
		return (n - nOut) / 2;     // rounds down: shifts left when parity differs
	}
	float inX(int i) {
		int nIn = numIn(), nOut = numOut();
		return slotX(i + inOffset(nIn, nOut), std::max(nIn, nOut));
	}
	float outX(int i) {
		int nIn = numIn(), nOut = numOut();
		return slotX(i + outOffset(nIn, nOut), std::max(nIn, nOut));
	}

	// Knobs: 5 columns max, row-major; a partial last row is centred.
	Vec knobPos(int i, bool label) {
		int n = numKnobs();
		int cols = std::min(n, KNOB_COLS);
		int row = i / KNOB_COLS, col = i % KNOB_COLS;
		int inRow = std::min(KNOB_COLS, n - row * KNOB_COLS);
		float slot = col + (cols - inRow) / 2;  // integer offset: always on a grid column
		float x = slotX(0, 1);  // placeholder to keep EDGE_PAD in one place
		(void) x;
		float usable = box.size.x - 2.f * EDGE_PAD;
		float px = EDGE_PAD + usable * (slot + 0.5f) / std::max(cols, 1);
		float y = (label ? KNOB_LABEL_Y0 : KNOB_Y0) + row * KNOB_PITCH;
		return Vec(px, y);
	}

	void layout() {
		int nIn = numIn(), nOut = numOut(), nK = numKnobs();
		for (int i = 0; i < MAX_IO; i++) {
			bool showIn = i < nIn, showOut = i < nOut;
			if (!showIn && ins[i]->isVisible())
				APP->scene->rack->clearCablesOnPort(ins[i]);
			if (!showOut && outs[i]->isVisible())
				APP->scene->rack->clearCablesOnPort(outs[i]);
			ins[i]->setVisible(showIn);
			outs[i]->setVisible(showOut);
			if (showIn)
				ins[i]->box.pos = Vec(inX(i), IN_ROW_Y).minus(ins[i]->box.size.div(2.f));
			if (showOut)
				outs[i]->box.pos = Vec(outX(i), OUT_ROW_Y).minus(outs[i]->box.size.div(2.f));
		}
		for (int i = 0; i < MAX_KNOBS; i++) {
			knobs[i]->setVisible(i < nK);
			if (i < nK)
				knobs[i]->box.pos = knobPos(i, false).minus(knobs[i]->box.size.div(2.f));
		}
		nameField->box.pos = Vec(6.f, NAME_Y);
		nameField->box.size = Vec(box.size.x - 12.f, NAME_H);
		handle->box.pos = Vec(box.size.x - handle->box.size.x, 0.f);
	}

	void step() override {
		Container* m = mod();
		if (m && m->id >= 0 && m->builtType != m->innerType)
			m->buildInner();
		if (m)
			m->syncInputCables();
		float targetW = (m ? m->widthHP : 11.f) * RACK_GRID_WIDTH;
		int sig = numIn() * 10000 + numOut() * 100 + numKnobs();
		if (m && m->widthHP < m->minHP())
			m->autoWiden();
		if (box.size.x != targetW || sig != lastSig) {
			box.size.x = targetW;
			lastSig = sig;
			layout();
		}
		ModuleWidget::step();
	}

	void drawLabel(NVGcontext* vg, const std::string& s, float cx, float cy, NVGcolor col, float size = 11.f) {
		std::shared_ptr<Font> font = APP->window->loadFont(asset::system("res/fonts/ShareTechMono-Regular.ttf"));
		if (!font)
			return;
		nvgFontFaceId(vg, font->handle);
		nvgFontSize(vg, size);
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

		Container* m = mod();
		int nIn = numIn(), nOut = numOut(), nK = numKnobs();
		float cell = (box.size.x - 2.f * EDGE_PAD) / std::max(std::max(nIn, nOut), 1);
		float halfOut = std::min(cell, 44.f) / 2.f;

		for (int i = 0; i < nIn; i++)
			drawLabel(vg, m ? m->inLabels[i] : string::f("IN%d", i + 1), inX(i),
				IN_ROW_Y - JACK_R - LABEL_H / 2.f, nvgRGB(0, 0, 0));

		for (int i = 0; i < nOut; i++) {
			float x = outX(i);
			// Black square around label + jack, white label text.
			nvgBeginPath(vg);
			nvgRect(vg, x - halfOut + 1.f, OUT_ROW_Y - JACK_R - LABEL_H - 2.f, 2.f * halfOut - 2.f, JACK_R * 2.f + LABEL_H + 6.f);
			nvgFillColor(vg, nvgRGB(0, 0, 0));
			nvgFill(vg);
			drawLabel(vg, m ? m->outLabels[i] : string::f("OUT%d", i + 1), x,
				OUT_ROW_Y - JACK_R - LABEL_H / 2.f, nvgRGB(255, 255, 255));
		}

		for (int i = 0; i < nK; i++) {
			Vec p = knobPos(i, true);
			drawLabel(vg, m ? m->knobLabels[i] : string::f("K%d", i + 1), p.x, p.y, nvgRGB(0, 0, 0), 9.f);
			// Travel arc + detent dot: dot at the start of travel (unipolar) or top centre (bipolar).
			Vec kc = knobs[i]->box.pos.plus(knobs[i]->box.size.div(2.f));
			float r = knobs[i]->box.size.x / 2.f + 3.f;
			float minA = -0.83f * M_PI, maxA = 0.83f * M_PI;
			bool bip = m && m->knobBipolar[i];
			nvgBeginPath(vg);
			nvgArc(vg, kc.x, kc.y, r, minA - M_PI / 2.f, maxA - M_PI / 2.f, NVG_CW);
			nvgStrokeColor(vg, nvgRGB(0, 0, 0));
			nvgStrokeWidth(vg, 1.f);
			nvgStroke(vg);
			float da = (bip ? 0.f : minA) - M_PI / 2.f;
			nvgBeginPath(vg);
			nvgCircle(vg, kc.x + r * std::cos(da), kc.y + r * std::sin(da), 2.2f);
			nvgFillColor(vg, nvgRGB(0, 0, 0));
			nvgFill(vg);
		}
		ModuleWidget::draw(args);
	}

	void appendContextMenu(Menu* menu) override {
		Container* m = mod();
		if (!m)
			return;
		menu->addChild(new MenuSeparator);

		menu->addChild(createSubmenuItem("Inputs", string::f("%d", m->numIn), [=](Menu* sub) {
			for (int n = 0; n <= MAX_IO; n++)
				sub->addChild(createCheckMenuItem(string::f("%d", n), "",
					[=]() { return m->numIn == n; },
					[=]() { m->numIn = n; m->autoWiden(); }));
		}));
		menu->addChild(createSubmenuItem("Outputs", string::f("%d", m->numOut), [=](Menu* sub) {
			for (int n = 1; n <= MAX_IO; n++)
				sub->addChild(createCheckMenuItem(string::f("%d", n), "",
					[=]() { return m->numOut == n; },
					[=]() { m->numOut = n; m->autoWiden(); }));
		}));
		menu->addChild(createSubmenuItem("Knobs", string::f("%d", m->numKnobs), [=](Menu* sub) {
			for (int n = 0; n <= MAX_KNOBS; n++)
				sub->addChild(createCheckMenuItem(string::f("%d", n), "",
					[=]() { return m->numKnobs == n; },
					[=]() { m->numKnobs = n; m->autoWiden(); }));
		}));
		static const char* innerNames[] = {"None (passthrough)", "Test gain (built-in)", "Fundamental VCO (experimental)"};
		menu->addChild(createSubmenuItem("Inner module", innerNames[m->innerType], [=](Menu* sub) {
			for (int t = 0; t < Container::INNER_LEN; t++)
				sub->addChild(createCheckMenuItem(innerNames[t], "",
					[=]() { return m->innerType == t; },
					[=]() {
						if (m->innerStateJ) { json_decref(m->innerStateJ); m->innerStateJ = nullptr; }
						m->innerType = t;
					}));
			if (!m->innerInfo.empty()) {
				sub->addChild(new MenuSeparator);
				for (const std::string& line : string::split(m->innerInfo, "\n"))
					if (!line.empty())
						sub->addChild(createMenuLabel(line));
			}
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
		menu->addChild(createSubmenuItem("Knob settings", "", [=](Menu* sub) {
			for (int i = 0; i < m->numKnobs; i++) {
				sub->addChild(createSubmenuItem(string::f("Knob %d", i + 1), m->knobLabels[i], [=](Menu* ksub) {
					ksub->addChild(createCheckMenuItem("Bipolar (centre detent, -1..+1)", "",
						[=]() { return m->knobBipolar[i]; },
						[=]() { m->setKnobBipolar(i, !m->knobBipolar[i]); }));
					ksub->addChild(createMenuLabel("Label"));
					ksub->addChild(new LabelField(&m->knobLabels[i]));
				}));
			}
		}));
	}
};

Model* modelContainer = createModel<Container, ContainerWidget>("Container");
