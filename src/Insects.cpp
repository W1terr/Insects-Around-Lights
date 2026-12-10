#include "Insects.h"

#include "Sounds.h"

namespace Insects
{
	namespace
	{
		using Vec = RE::NiPoint3;

		constexpr const char* kModel = "InsectsAroundLights\\Insects.nif";  // under meshes\

		constexpr float       kScanInterval = 0.25f;   // seconds between looks at the scene's lights
		constexpr float       kLightGrace = 1.0f;      // a light missing from the scene this long is gone
		constexpr float       kForget = 7000.0f;       // insects this far from the camera go
		constexpr std::size_t kMaxMoths = 260;
		constexpr std::size_t kMaxFireflies = 200;
		constexpr float       kPi = 3.14159265f;
		constexpr float       kFlutterRange = 170.0f;  // a moth this close to the camera is heard
		constexpr float       kBuzzRange = 200.0f;

		std::mt19937 rng{ std::random_device{}() };

		float Random(float a_min, float a_max) { return std::uniform_real_distribution<float>(a_min, a_max)(rng); }
		bool  Chance(float a_p) { return Random(0.0f, 1.0f) < a_p; }

		Vec RandomDir()
		{
			const float z = Random(-1.0f, 1.0f);
			const float a = Random(0.0f, 2.0f * kPi);
			const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
			return { r * std::cos(a), r * std::sin(a), z };
		}

		float Smooth(float a_edge0, float a_edge1, float a_x)
		{
			const float t = std::clamp((a_x - a_edge0) / (a_edge1 - a_edge0), 0.0f, 1.0f);
			return t * t * (3.0f - 2.0f * t);
		}

		Vec Normalized(const Vec& a_v, const Vec& a_fallback = { 0.0f, 0.0f, 1.0f })
		{
			const float len = a_v.Length();
			return len > 1e-4f ? a_v * (1.0f / len) : a_fallback;
		}

		bool Contains(std::string_view a_text, std::string_view a_word)
		{
			return a_text.find(a_word) != std::string_view::npos;
		}

		std::string Lower(const char* a_text)
		{
			std::string out(a_text ? a_text : "");
			std::ranges::transform(out, out.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
			return out;
		}

		// ---- lights

		struct Light
		{
			RE::NiPointer<RE::NiLight> light;     // kept alive while we know it
			RE::FormID                 owner{ 0 };  // the reference it belongs to (0: none found)
			std::size_t                kind{ Settings::kSources };  // Settings::Source, kSources = no insects for it
			std::string                what;      // for the log
			Vec                        pos;
			Vec                        vel;
			bool                       hasPos{ false };
			float                      lastSeen{ 0.0f };
			float                      scale{ 1.0f };  // how wide its swarm circles
			bool                       wanted{ false };
			int                        wantMoths{ 0 };
			int                        wantFireflies{ 0 };
			int                        moths{ 0 };      // counted at every look at the lights
			int                        fireflies{ 0 };
			float                      nextSpawn{ 0.0f };
			float                      nextLeave{ 0.0f };
			float                      crowd{ 0.0f };   // while choosing: how close the other lights are
			float                      roll{ 0.5f };    // fixed per light: rounds its share up or down
			bool                       cold{ false };   // in a cold place (looked at again when it moved)
			bool                       coldKnown{ false };
			Vec                        coldAt;
		};

		// ---- insects

		enum class Kind
		{
			kMoth,
			kFirefly
		};

		enum class State
		{
			kFree,
			kArrive,  // flying in to its light
			kCircle,
			kLeave    // off and away (no light, day, too many)
		};

		struct Insect
		{
			State                         state{ State::kFree };
			Light*                        light{ nullptr };
			RE::NiPointer<RE::NiAVObject> node;   // a moth: a node with both wings; a firefly: its glow card
			RE::NiPointer<RE::NiAVObject> wingL;
			RE::NiPointer<RE::NiAVObject> wingR;
			Vec                           pos;
			Vec                           vel;
			Vec                           fwd{ 0.0f, 1.0f, 0.0f };
			Vec                           axis{ 0.0f, 0.0f, 1.0f };  // a moth's circle
			Vec                           away;                      // leaving: where to
			float                         radius{ 40.0f };
			float                         spin{ 1.0f };
			float                         cruise{ 150.0f };
			float                         timer{ 0.0f };
			float                         jitterAt{ 0.0f };
			Vec                           jitter;
			float                         diveAt{ 0.0f };
			float                         diveUntil{ 0.0f };
			float                         changeAt{ 0.0f };
			float                         flap{ 0.0f };
			float                         flapRate{ 80.0f };
			float                         size{ 1.0f };
			float                         appear{ 0.0f };   // grows in, shrinks away
			std::array<float, 6>          seed{};
			float                         zBias{ 0.0f };
			float                         blink{ 0.0f };    // firefly: time in its blink cycle
			float                         blinkOn{ 0.6f };
			float                         blinkOff{ 1.5f };
			float                         glow{ 0.0f };
			float                         floor{ -1e9f };
			float                         floorAt{ -1.0f };
			float                         soundAt{ 0.0f };  // heard again no sooner than this
			bool                          shown{ false };
		};

		struct Pool
		{
			Kind                          kind;
			std::vector<Insect>           items;
			std::size_t                   active{ 0 };
			std::size_t                   used{ 0 };  // slots past this one are all free
		};

		Settings::Values tuning;
		std::uint32_t    tuningRevision{ 0 };

		RE::NiPointer<RE::NiNode>                  insectModel;
		std::array<RE::NiPointer<RE::NiAVObject>, 2> wingTemplatesL;
		std::array<RE::NiPointer<RE::NiAVObject>, 2> wingTemplatesR;
		RE::NiPointer<RE::NiAVObject>              fireflyTemplate;
		RE::NiPointer<RE::NiNode>                  container;

		std::vector<std::unique_ptr<Light>> lights;
		Pool                                moths{ Kind::kMoth };
		Pool                                fireflies{ Kind::kFirefly };

		float clock{ 0.0f };
		float nextScan{ 0.0f };
		float activity{ 0.0f };
		Vec   cameraPos;
		int   classifiedLogged{ 0 };

		std::mutex status_lock;
		Status     status;
		std::string lastWhy;

		bool InFirstPerson()
		{
			if (REL::Module::IsVR()) {
				return true;
			}
			const auto camera = RE::PlayerCamera::GetSingleton();
			return camera && camera->IsInFirstPerson();
		}

		// ---- what a light belongs to

		// What a model's path says: lamps first (a "candlelantern" is a lamp), then torches (a "torchsconce", the standing
		// "torchpermanent01"), then open fires, whose lights get no insects (campfires, braziers, hearths, forges).
		constexpr std::size_t kNoInsects = Settings::kSources;      // a campfire or another open fire
		constexpr std::size_t kUnknown = Settings::kSources + 1;    // nothing in the path tells

		constexpr std::array<std::string_view, 8> kLampWords{ "lantern", "lamp", "candle", "lightpost", "streetlight", "chandelier", "lighthouse", "lightpole" };
		constexpr std::array<std::string_view, 2> kTorchWords{ "torch", "sconce" };
		constexpr std::array<std::string_view, 12> kFireWords{ "campfire", "fire", "brazier", "bonfire", "pyre", "hearth", "forge", "smelter", "embers",
			"cookpot", "kiln", "spit" };

		std::size_t KindOfModel(std::string_view a_model)
		{
			const auto any = [&](const auto& a_words) { return std::ranges::any_of(a_words, [&](std::string_view w) { return Contains(a_model, w); }); };
			if (a_model.empty()) {
				return kUnknown;
			}
			return any(kLampWords) ? Settings::kLamp : any(kTorchWords) ? Settings::kTorch : any(kFireWords) ? kNoInsects : kUnknown;
		}

		std::string ModelOf(const RE::TESForm* a_base)
		{
			const auto model = a_base ? a_base->As<RE::TESModel>() : nullptr;
			return model ? Lower(model->GetModel()) : std::string();
		}

		// carries a torch (or any carried light) in a hand, or wears something with "lantern" in its model or name
		bool CarriesLight(RE::Actor* a_actor, std::string& a_what)
		{
			for (const bool left : { true, false }) {
				if (const auto item = a_actor->GetEquippedObject(left); item && item->Is(RE::FormType::Light)) {
					a_what = std::format("holds {}", item->GetName());
					return true;
				}
			}
			for (std::uint32_t bit = 0; bit < 32; ++bit) {
				const auto armor = a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
				if (armor && (Contains(Lower(armor->GetName()), "lantern") || Contains(Lower(armor->worldModels[0].GetModel()), "lantern"))) {
					a_what = std::format("wears {}", armor->GetName());
					return true;
				}
			}
			return false;
		}

		// the nearest thing around a light whose model tells what it is
		std::size_t KindAround(const RE::TESObjectCELL* a_cell, const Vec& a_at, const RE::TESObjectREFR* a_self, std::string& a_what)
		{
			std::size_t best = kUnknown;
			if (!a_cell) {
				return best;
			}
			float bestDist = 1e9f;
			a_cell->ForEachReferenceInRange(a_at, 200.0f, [&](RE::TESObjectREFR* a_ref) {
				const auto base = a_ref && a_ref != a_self && !a_ref->IsDisabled() && !a_ref->IsDeleted() ? a_ref->GetBaseObject() : nullptr;
				if (!base || base->Is(RE::FormType::NPC) || (base->Is(RE::FormType::Light) && !a_ref->Get3D())) {
					return RE::BSContainer::ForEachResult::kContinue;
				}
				const auto modelPath = ModelOf(base);
				const auto kind = KindOfModel(modelPath);
				const float d = kind != kUnknown ? a_ref->GetPosition().GetDistance(a_at) : 1e9f;
				if (d < bestDist) {
					bestDist = d;
					best = kind;
					a_what = std::format("next to {} ({:.0f} away)", modelPath, d);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return best;
		}

		bool IsWorldObject(const RE::TESForm* a_base)
		{
			using T = RE::FormType;
			return a_base->Is(T::Light) || a_base->Is(T::Static) || a_base->Is(T::MovableStatic) || a_base->Is(T::Furniture) || a_base->Is(T::Activator) ||
			       a_base->Is(T::Container) || a_base->Is(T::Door) || a_base->Is(T::Misc);
		}

		void Classify(Light& a_light)
		{
			const auto niLight = a_light.light.get();
			const Vec  at = niLight->world.translate;
			const auto ref = RE::TESObjectREFR::FindReferenceFor3D(niLight);
			const auto base = ref ? ref->GetBaseObject() : nullptr;
			a_light.owner = ref ? ref->GetFormID() : 0;
			a_light.kind = kNoInsects;
			std::string what;
			if (const auto actor = ref ? ref->As<RE::Actor>() : nullptr) {
				if (CarriesLight(actor, what)) {
					a_light.kind = actor->IsPlayerRef() ? Settings::kYours : Settings::kCarried;
				} else {
					what = "a light that isn't a torch or lantern (magic?)";
				}
				what = std::format("{} {}", actor->IsPlayerRef() ? "you:" : actor->GetName(), what);
			} else if (ref && !base) {
				what = "no base object";
			} else if (const auto light = base ? base->As<RE::TESObjectLIGH>() : nullptr; light && light->data.flags.any(RE::TES_LIGHT_FLAGS::kNegative)) {
				what = "a negative light";
			} else if (base && !IsWorldObject(base)) {
				what = std::format("{:08X} (form type {}): a spell, projectile or explosion", ref->GetFormID(), static_cast<int>(base->GetFormType()));
			} else {
				// a light placed in the world: its own model, else what stands next to it
				const auto own = ModelOf(base);
				a_light.kind = KindOfModel(own);
				what = own;
				if (a_light.kind == kUnknown) {
					const auto tes = RE::TES::GetSingleton();
					a_light.kind = KindAround(ref ? ref->GetParentCell() : tes ? tes->GetCell(at) : nullptr, at, ref, what);
				}
				if (a_light.kind == kUnknown) {
					a_light.kind = Settings::kOther;
					what = own.empty() ? "nothing around it" : own;
				}
				what = ref ? std::format("{:08X} {}", ref->GetFormID(), what) : std::format("no reference, {}", what);
			}
			a_light.what = std::move(what);
			a_light.scale = a_light.kind <= Settings::kCarried ? 0.85f : 1.0f;
			if (classifiedLogged < 40 || tuning.debugLog) {
				++classifiedLogged;
				logs::info("light at {:.0f}, {:.0f}, {:.0f}: {} ({})", at.x, at.y, at.z,
					a_light.kind < Settings::kSources ? Settings::kSourceNames[a_light.kind] : "no insects", a_light.what);
			}
		}

		// ---- cold places: the snowy north is Skyrim.esm's WeatherSnow region (Windhelm, Winterhold, Dawnstar, the Pale).
		// Exterior cells of Skyrim list their regions; a city's own world (Windhelm's streets) lists none of the land
		// around it, so there the light's position is tested against the region's outline (same coordinates).

		constexpr RE::FormID kSnowRegion = 0xC5853;  // WeatherSnow, Skyrim.esm (WeatherMountains also covers Solitude)

		RE::TESRegion* snowRegion{ nullptr };

		bool InOutline(RE::TESRegionPointList& a_points, float a_x, float a_y)
		{
			if (a_x < a_points.minimums.x || a_x > a_points.maximums.x || a_y < a_points.minimums.y || a_y > a_points.maximums.y) {
				return false;
			}
			const RE::TESRegionPoint* last = nullptr;
			for (const auto* point : a_points) {
				if (point) {
					last = point;
				}
			}
			bool inside = false;
			for (const auto* point : a_points) {
				if (!point || !last) {
					continue;
				}
				const auto& a = point->point;
				const auto& b = last->point;
				if ((a.y > a_y) != (b.y > a_y) && a_x < (b.x - a.x) * (a_y - a.y) / (b.y - a.y) + a.x) {
					inside = !inside;
				}
				last = point;
			}
			return inside;
		}

		bool InSnowOutline(float a_x, float a_y)
		{
			if (!snowRegion->pointLists) {
				return false;
			}
			return std::ranges::any_of(*snowRegion->pointLists, [&](RE::TESRegionPointList* a_points) { return a_points && InOutline(*a_points, a_x, a_y); });
		}

		bool IsCold(const Vec& a_pos)
		{
			const auto tes = RE::TES::GetSingleton();
			const auto cell = snowRegion && tes ? tes->GetCell(a_pos) : nullptr;
			if (!cell || !cell->IsExteriorCell()) {
				return false;
			}
			const auto world = cell->GetRuntimeData().worldSpace;
			if (world && world == snowRegion->worldSpace) {
				if (const auto regions = cell->GetRegionList(false)) {
					return std::ranges::find(*regions, snowRegion) != regions->end();
				}
				return InSnowOutline(a_pos.x, a_pos.y);
			}
			for (auto parent = world ? world->parentWorld : nullptr; parent; parent = parent->parentWorld) {
				if (parent == snowRegion->worldSpace) {
					return InSnowOutline(a_pos.x, a_pos.y);
				}
			}
			return false;
		}

		bool IsCold(Light& a_light)
		{
			if (!a_light.coldKnown || (a_light.pos - a_light.coldAt).SqrLength() > 256.0f * 256.0f) {
				const bool was = a_light.cold;
				a_light.cold = IsCold(a_light.pos);
				if (tuning.debugLog && (!a_light.coldKnown || was != a_light.cold)) {
					logs::debug("light at {:.0f}, {:.0f}, {:.0f}: {}", a_light.pos.x, a_light.pos.y, a_light.pos.z, a_light.cold ? "in a cold place" : "not cold");
				}
				a_light.coldKnown = true;
				a_light.coldAt = a_light.pos;
			}
			return a_light.cold;
		}

		// ---- insects in and out of the scene

		std::span<Insect> InUse(Pool& a_pool) { return std::span(a_pool.items).first(a_pool.used); }

		Insect* Acquire(Pool& a_pool)
		{
			for (std::size_t i = 0; i < a_pool.items.size(); ++i) {
				auto& insect = a_pool.items[i];
				if (insect.state != State::kFree) {
					continue;
				}
				a_pool.used = std::max(a_pool.used, i + 1);
				if (!insect.node) {
					if (a_pool.kind == Kind::kMoth) {
						const std::size_t variant = Chance(0.55f) ? 0 : 1;
						const auto        node = RE::NiNode::Create(2);
						const auto        l = wingTemplatesL[variant] ? wingTemplatesL[variant]->Clone() : nullptr;
						const auto        r = wingTemplatesR[variant] ? wingTemplatesR[variant]->Clone() : nullptr;
						const auto        wl = l ? netimmerse_cast<RE::NiAVObject*>(l) : nullptr;
						const auto        wr = r ? netimmerse_cast<RE::NiAVObject*>(r) : nullptr;
						if (!node || !wl || !wr) {
							return nullptr;
						}
						node->AttachChild(wl, true);
						node->AttachChild(wr, true);
						insect.node.reset(node);
						insect.wingL.reset(wl);
						insect.wingR.reset(wr);
					} else {
						const auto clone = fireflyTemplate ? fireflyTemplate->Clone() : nullptr;
						const auto card = clone ? netimmerse_cast<RE::NiAVObject*>(clone) : nullptr;
						if (!card) {
							return nullptr;
						}
						insect.node.reset(card);
					}
				}
				return &insect;
			}
			return nullptr;
		}

		void Free(Pool& a_pool, Insect& a_insect)
		{
			if (a_insect.state != State::kFree && a_pool.active > 0) {
				--a_pool.active;
			}
			a_insect.state = State::kFree;
			a_insect.light = nullptr;
			a_insect.shown = false;
			if (a_insect.node && a_insect.node->parent) {
				a_insect.node->parent->DetachChild(a_insect.node.get());
			}
		}

		void Seed(Insect& a_insect)
		{
			for (auto& s : a_insect.seed) {
				s = Random(0.0f, 2.0f * kPi);
			}
			a_insect.soundAt = clock + Random(1.0f, 4.0f);
		}

		void NewOrbit(Insect& a_m, const Light& a_light)
		{
			a_m.axis = Normalized({ Random(-0.6f, 0.6f), Random(-0.6f, 0.6f), 1.0f });
			a_m.radius = Random(16.0f, 52.0f) * a_light.scale * tuning.swarmSize;
			a_m.spin = Chance(0.5f) ? 1.0f : -1.0f;
			a_m.cruise = Random(100.0f, 180.0f) * tuning.speed;
			a_m.changeAt = clock + Random(2.5f, 6.0f);
		}

		void SpawnMoth(Light& a_light)
		{
			const auto m = Acquire(moths);
			if (!m) {
				return;
			}
			Seed(*m);
			Vec dir = RandomDir();
			dir.z = std::abs(dir.z) * 0.6f - 0.1f;
			dir = Normalized(dir);
			m->pos = a_light.pos + dir * Random(260.0f, 420.0f);
			m->vel = dir * -Random(80.0f, 150.0f);
			m->fwd = Normalized(m->vel);
			m->light = &a_light;
			m->state = State::kArrive;
			m->timer = 0.0f;
			m->appear = 0.0f;
			m->size = Random(0.8f, 1.2f);
			m->flap = Random(0.0f, 2.0f * kPi);
			m->flapRate = 2.0f * kPi * Random(10.0f, 14.0f);
			m->diveAt = clock + Random(2.0f, 6.0f);
			m->diveUntil = 0.0f;
			m->floorAt = -1.0f;
			NewOrbit(*m, a_light);
			++moths.active;
		}

		void SpawnFirefly(Light& a_light)
		{
			const auto f = Acquire(fireflies);
			if (!f) {
				return;
			}
			Seed(*f);
			Vec dir = RandomDir();
			dir.z *= 0.4f;
			f->radius = Random(60.0f, 140.0f) * a_light.scale * tuning.swarmSize;
			f->pos = a_light.pos + dir * f->radius;
			f->vel = {};
			f->light = &a_light;
			f->state = State::kCircle;
			f->timer = 0.0f;
			f->appear = 1.0f;
			f->size = Random(0.8f, 1.2f);
			f->zBias = Random(-25.0f, 30.0f);
			f->blinkOn = Random(0.5f, 1.0f);
			f->blinkOff = Random(0.6f, 2.2f);
			f->blink = f->blinkOn + Random(0.0f, f->blinkOff);  // starts dark: they light up one by one
			f->glow = 0.0f;
			f->cruise = Random(0.6f, 1.2f);
			f->floorAt = -1.0f;
			++fireflies.active;
		}

		void Leave(Insect& a_insect)
		{
			if (a_insect.state == State::kLeave || a_insect.state == State::kFree) {
				return;
			}
			Vec away = a_insect.light ? a_insect.pos - a_insect.light->pos : RandomDir();
			away.z = std::abs(away.z) + 0.3f;
			a_insect.away = Normalized(away + RandomDir() * 0.4f);
			a_insect.state = State::kLeave;
			a_insect.timer = 0.0f;
			a_insect.light = nullptr;
		}

		// ---- the container (as in Responsive Grounds): hangs from the node your character's 3D hangs from, which the
		// game always draws and lights; it undoes that node's transform, so the insects' positions are world positions

		bool AttachContainer(RE::PlayerCharacter* a_player)
		{
			const auto root = a_player->Get3D(false);
			auto       parent = root ? root->parent : nullptr;
			if (!parent) {
				const auto shown = a_player->Get3D(InFirstPerson());
				parent = shown ? shown->AsNode() : nullptr;
			}
			if (!parent || !container) {
				return false;
			}
			if (container->parent != parent) {
				if (container->parent) {
					container->parent->DetachChild(container.get());
				}
				parent->AttachChild(container.get(), true);
				logs::info("insect node attached to '{}' (under {})", parent->name.c_str(), parent->parent ? parent->parent->name.c_str() : "nothing");
			}
			container->local = parent->world.Invert();
			return true;
		}

		void DetachContainer()
		{
			if (container && container->parent) {
				container->parent->DetachChild(container.get());
			}
		}

		void FreeAll()
		{
			for (auto* pool : { &moths, &fireflies }) {
				for (auto& insect : pool->items) {
					Free(*pool, insect);
				}
				pool->active = 0;
				pool->used = 0;
			}
		}

		void ForgetLights()
		{
			for (auto* pool : { &moths, &fireflies }) {
				for (auto& insect : pool->items) {
					insect.light = nullptr;
				}
			}
			lights.clear();
		}

		// ---- winter: Seasons of Skyrim's season when it's installed (its months, or a permanent season), else the game
		// calendar's winter months (Evening Star, Morning Star, Sun's Dawn: Seasons of Skyrim's defaults)

		using SeasonFunction = std::uint32_t (*)();  // po3_SeasonsOfSkyrim.dll export: 0 none, 1 winter, 2 spring, 3 summer, 4 autumn
		SeasonFunction seasonsOfSkyrim{ nullptr };
		bool           winter{ false };
		float          nextSeasonLook{ 0.0f };

		void FindSeasonsOfSkyrim()
		{
			if (const auto module = REX::W32::GetModuleHandleW(L"po3_SeasonsOfSkyrim.dll")) {
				seasonsOfSkyrim = reinterpret_cast<SeasonFunction>(REX::W32::GetProcAddress(module, "GetCurrentSeason"));
			}
			logs::info("winter: {}", seasonsOfSkyrim ? "Seasons of Skyrim tells the season" : "the game calendar (Evening Star to Sun's Dawn)");
		}

		bool IsWinter()
		{
			if (clock < nextSeasonLook) {
				return winter;
			}
			nextSeasonLook = clock + 2.0f;
			const bool was = winter;
			const auto season = seasonsOfSkyrim ? seasonsOfSkyrim() : 0;
			if (season != 0) {
				winter = season == 1;
			} else {
				const auto calendar = RE::Calendar::GetSingleton();
				const auto month = calendar ? calendar->GetMonth() : 7;
				winter = month == RE::Calendar::Month::kEveningStar || month == RE::Calendar::Month::kMorningStar || month == RE::Calendar::Month::kSunsDawn;
			}
			if (winter != was) {
				logs::info("winter: {}", winter ? "it's winter now" : "winter is over");
			}
			return winter;
		}

		// ---- night, weather, place

		float Activity(RE::PlayerCharacter* a_player, const char*& a_why)
		{
			const auto cell = a_player->GetParentCell();
			if (!cell) {
				a_why = "no cell";
				return 0.0f;
			}
			const bool inside = cell->IsInteriorCell();
			if (inside && !tuning.indoors) {
				a_why = "indoors";
				return 0.0f;
			}
			if (!inside && tuning.noWinter && IsWinter()) {
				a_why = "winter";
				return 0.0f;
			}
			if (!inside && tuning.noRainSnow) {
				if (const auto sky = RE::Sky::GetSingleton(); sky && (sky->IsRaining() || sky->IsSnowing())) {
					a_why = "rain or snow";
					return 0.0f;
				}
			}
			if (tuning.nightStart == tuning.nightEnd) {
				return 1.0f;
			}
			const auto calendar = RE::Calendar::GetSingleton();
			const float hour = calendar ? calendar->GetHour() : 0.0f;
			const float length = static_cast<float>((tuning.nightEnd - tuning.nightStart + 24) % 24);
			const float since = std::fmod(hour - static_cast<float>(tuning.nightStart) + 24.0f, 24.0f);
			if (since >= length) {
				a_why = "daytime";
				return 0.0f;
			}
			return std::min(Smooth(0.0f, 0.75f, since), Smooth(0.0f, 0.75f, length - since));
		}

		// ---- the scene's lights

		void ScanLights()
		{
			const auto ssn = RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0];
			if (!ssn) {
				return;
			}
			auto& data = ssn->GetRuntimeData();
			auto  see = [&](RE::BSLight* a_bsLight) {
                if (!a_bsLight || !a_bsLight->light || a_bsLight->ambientLight) {
                    return;
                }
                const auto niLight = a_bsLight->light.get();
                if (!netimmerse_cast<RE::NiPointLight*>(niLight)) {
                    return;
                }
                for (const auto& known : lights) {
                    if (known->light.get() == niLight) {
                        known->lastSeen = clock;
                        return;
                    }
                }
                auto light = std::make_unique<Light>();
                light->light.reset(niLight);
                light->lastSeen = clock;
                light->roll = Random(0.0f, 1.0f);
                Classify(*light);
                lights.push_back(std::move(light));
			};
			for (const auto& bsLight : data.activeLights) {
				see(bsLight.get());
			}
			for (const auto& bsLight : data.activeShadowLights) {
				see(bsLight.get());
			}

			// lights gone from the scene: their insects move over to another light of the same owner (your torch's
			// light in first and third person), else they leave
			for (auto it = lights.begin(); it != lights.end();) {
				auto& gone = **it;
				if (clock - gone.lastSeen <= kLightGrace) {
					++it;
					continue;
				}
				Light* heir = nullptr;
				if (gone.owner != 0) {
					for (const auto& other : lights) {
						if (other.get() != &gone && other->owner == gone.owner && other->kind == gone.kind && clock - other->lastSeen <= kLightGrace) {
							heir = other.get();
							break;
						}
					}
				}
				for (auto* pool : { &moths, &fireflies }) {
					for (auto& insect : InUse(*pool)) {
						if (insect.light != &gone) {
							continue;
						}
						if (heir) {
							insect.light = heir;
							if (insect.state == State::kCircle && pool->kind == Kind::kMoth) {
								insect.state = State::kArrive;
							}
						} else {
							Leave(insect);
						}
					}
				}
				it = lights.erase(it);
			}
		}

		// every frame: where the lights with insects are and how fast they move (your torch walking with you)
		void TrackLights(float a_dt)
		{
			for (const auto& light : lights) {
				if (light->kind >= Settings::kSources) {
					continue;
				}
				const Vec at = light->light->world.translate;
				if (light->hasPos) {
					const Vec moved = at - light->pos;
					if (moved.SqrLength() > 600.0f * 600.0f) {
						light->vel = {};  // jumped (teleport, cell load)
					} else {
						const float k = 1.0f - std::exp(-6.0f * a_dt);
						light->vel += (moved * (1.0f / a_dt) - light->vel) * k;
					}
				}
				light->pos = at;
				light->hasPos = true;
			}
		}

		// how many insects a share of a light gets: the whole part, plus one more by the light's own fixed roll
		// (so 1.4 moths is 1 or 2 depending on the light, and doesn't flicker between them)
		int Portion(float a_amount, float a_roll)
		{
			const float whole = std::floor(a_amount);
			return static_cast<int>(whole) + (a_amount - whole > a_roll ? 1 : 0);
		}

		// The nearest lights of the kinds that are on get insects, as many as the settings and the hour say. Lights
		// close together share them: a lantern next to a torch, the two lights of a standing torch, your torch by a
		// street lamp. Each light's share is 1 / (1 + how close the others are): two lights in one spot get half each,
		// lights 600 units apart are on their own.
		void ChooseLights()
		{
			constexpr float kCrowdNear = 120.0f;  // closer than this: the same spot
			constexpr float kCrowdFar = 600.0f;   // farther: no sharing

			std::vector<std::pair<float, Light*>> candidates;
			for (const auto& light : lights) {
				light->wanted = false;
				light->wantMoths = 0;
				light->wantFireflies = 0;
				if (light->kind >= Settings::kSources || !light->hasPos || !tuning.sources[light->kind].enabled ||
					tuning.sources[light->kind].amount <= 0.0f || clock - light->lastSeen > 0.5f || (tuning.noCold && IsCold(*light))) {
					continue;
				}
				const float d = light->pos.GetDistance(cameraPos);
				if (d <= tuning.distance) {
					candidates.emplace_back(light->kind == Settings::kYours ? -1.0f : d, light.get());
				}
			}
			for (std::size_t i = 0; i < candidates.size(); ++i) {
				auto& a = *candidates[i].second;
				for (std::size_t j = i + 1; j < candidates.size(); ++j) {
					auto&       b = *candidates[j].second;
					const float d2 = (a.pos - b.pos).SqrLength();
					if (d2 >= kCrowdFar * kCrowdFar) {
						continue;
					}
					const float close = 1.0f - Smooth(kCrowdNear, kCrowdFar, std::sqrt(d2));
					a.crowd += close;
					b.crowd += close;
				}
			}
			std::ranges::sort(candidates, {}, &std::pair<float, Light*>::first);
			const std::size_t count = std::min(candidates.size(), static_cast<std::size_t>(tuning.maxLights));
			for (std::size_t i = 0; i < candidates.size(); ++i) {
				auto& light = *candidates[i].second;
				const float share = 1.0f / (1.0f + light.crowd);  // of a full swarm
				light.crowd = 0.0f;
				if (i >= count) {
					continue;
				}
				const float n = tuning.sources[light.kind].amount * activity * share;
				light.wanted = true;
				light.wantMoths = Portion(static_cast<float>(tuning.moths) * n, light.roll);
				light.wantFireflies = Portion(static_cast<float>(tuning.fireflies) * n, 1.0f - light.roll);
			}
		}

		void CountInsects()
		{
			for (const auto& light : lights) {
				light->moths = 0;
				light->fireflies = 0;
			}
			for (auto* pool : { &moths, &fireflies }) {
				for (std::size_t i = 0; i < pool->used; ++i) {
					const auto& insect = pool->items[i];
					if (insect.light && insect.state != State::kFree && insect.state != State::kLeave) {
						++(pool->kind == Kind::kMoth ? insect.light->moths : insect.light->fireflies);
					}
				}
			}
		}

		// a light close by that wants one more of this kind
		Light* Taker(const Light& a_from, Kind a_kind)
		{
			constexpr float kReach = 700.0f;
			Light*          best = nullptr;
			float           bestD2 = kReach * kReach;
			for (const auto& light : lights) {
				const bool wants = a_kind == Kind::kMoth ? light->moths < light->wantMoths : light->fireflies < light->wantFireflies;
				if (light.get() == &a_from || !light->wanted || !wants) {
					continue;
				}
				if (const float d2 = (light->pos - a_from.pos).SqrLength(); d2 < bestD2) {
					bestD2 = d2;
					best = light.get();
				}
			}
			return best;
		}

		// one insect too many at a light: it flies over to a light nearby that wants one, else away
		void SendOneAway(Pool& a_pool, Light& a_light)
		{
			for (std::size_t i = 0; i < a_pool.used; ++i) {
				auto& insect = a_pool.items[i];
				if (insect.light != &a_light || insect.state == State::kFree || insect.state == State::kLeave) {
					continue;
				}
				if (const auto taker = Taker(a_light, a_pool.kind)) {
					insect.light = taker;
					++(a_pool.kind == Kind::kMoth ? taker->moths : taker->fireflies);
					if (a_pool.kind == Kind::kMoth && insect.state == State::kCircle) {
						insect.state = State::kArrive;
						insect.timer = 0.0f;
						NewOrbit(insect, *taker);
					}
				} else {
					Leave(insect);
				}
				return;
			}
		}

		// one insect at a time comes or goes for each light
		void Populate()
		{
			for (const auto& light : lights) {
				auto& l = *light;
				if (l.kind >= Settings::kSources) {
					continue;
				}
				if ((l.moths > l.wantMoths || l.fireflies > l.wantFireflies) && clock >= l.nextLeave) {
					if (l.moths > l.wantMoths) {
						SendOneAway(moths, l);
						--l.moths;
					}
					if (l.fireflies > l.wantFireflies) {
						SendOneAway(fireflies, l);
						--l.fireflies;
					}
					l.nextLeave = clock + Random(0.3f, 0.8f);
				}
				if (!l.wanted || clock < l.nextSpawn || l.vel.SqrLength() > 320.0f * 320.0f) {
					continue;  // a light running away (you sprinting with a torch) gets no new ones
				}
				const bool needM = l.moths < l.wantMoths;
				const bool needF = l.fireflies < l.wantFireflies;
				if (!needM && !needF) {
					continue;
				}
				const float fullM = l.wantMoths > 0 ? static_cast<float>(l.moths) / static_cast<float>(l.wantMoths) : 1.0f;
				const float fullF = l.wantFireflies > 0 ? static_cast<float>(l.fireflies) / static_cast<float>(l.wantFireflies) : 1.0f;
				if (needM && (!needF || fullM <= fullF)) {
					SpawnMoth(l);
					++l.moths;
				} else {
					SpawnFirefly(l);
					++l.fireflies;
				}
				l.nextSpawn = clock + Random(0.2f, 0.7f);
			}
		}

		// ---- flight

		void KeepAboveGround(Insect& a_insect)
		{
			if (clock >= a_insect.floorAt) {
				a_insect.floorAt = clock + Random(0.6f, 1.2f);
				float      height = 0.0f;
				const auto tes = RE::TES::GetSingleton();
				a_insect.floor = tes && tes->GetLandHeight(a_insect.pos, height) ? height : -1e9f;
			}
			if (a_insect.pos.z < a_insect.floor + 6.0f) {
				a_insect.pos.z = a_insect.floor + 6.0f;
				a_insect.vel.z = std::max(a_insect.vel.z, 20.0f);
			}
		}

		// a moth out of the camera's face (your own torch in first person)
		void KeepFromCamera(Insect& a_insect)
		{
			const Vec   off = a_insect.pos - cameraPos;
			const float d = off.Length();
			constexpr float kNear = 24.0f;
			if (d < kNear) {
				const Vec dir = Normalized(off, RandomDir());
				a_insect.pos = cameraPos + dir * kNear;
				a_insect.vel += dir * 150.0f;
			}
		}

		// an insect close to the camera is heard now and then (farther away: looked at again in a moment)
		void Hear(Insect& a_insect, Sounds::Sound a_sound, float a_range, float a_minWait, float a_maxWait)
		{
			if (clock < a_insect.soundAt || a_insect.appear <= 0.5f) {
				return;
			}
			const float d2 = (a_insect.pos - cameraPos).SqrLength();
			if (d2 >= a_range * a_range) {
				a_insect.soundAt = clock + 0.2f;
				return;
			}
			const bool played = Sounds::Play(a_sound, a_insect.pos, 1.0f - 0.4f * std::sqrt(d2) / a_range);
			a_insect.soundAt = clock + (played ? Random(a_minWait, a_maxWait) : Random(0.3f, 1.0f));
		}

		void StepMoth(Insect& a_m, float a_dt)
		{
			a_m.timer += a_dt;
			const Light* light = a_m.light;
			Vec          desired = a_m.vel;
			float        steer = 0.0f;
			const float  maxSpeed = 420.0f * tuning.speed;

			if (!light && a_m.state != State::kLeave) {
				Leave(a_m);
			}
			switch (a_m.state) {
			case State::kArrive:
			case State::kCircle:
				{
					const Vec   rel = a_m.pos - light->pos;
					const float d = rel.Length();
					const Vec   n = Normalized(rel);
					if (a_m.state == State::kArrive) {
						desired = n * -(a_m.cruise * 1.6f) + light->vel;
						steer = 3.0f;
						if (d < a_m.radius * 1.4f) {
							a_m.state = State::kCircle;
						} else if (d > 1500.0f && a_m.timer > 3.0f) {
							Leave(a_m);  // can't catch up
						}
						break;
					}
					if (d > 700.0f) {
						a_m.state = State::kArrive;
						a_m.timer = 0.0f;
						break;
					}
					if (clock >= a_m.changeAt) {
						NewOrbit(a_m, *light);
					}
					if (clock >= a_m.diveAt && a_m.diveUntil < clock - 1.0f) {
						a_m.diveUntil = clock + Random(0.2f, 0.45f);  // a dash at the flame
						a_m.diveAt = clock + Random(1.5f, 5.0f);
					}
					if (clock < a_m.diveUntil) {
						desired = n * -(a_m.cruise * 1.8f) + light->vel;
						steer = 7.0f;
						if (d < 9.0f) {
							a_m.vel = (n + RandomDir() * 0.6f) * (a_m.cruise * 1.5f) + light->vel;  // bump, and away
							a_m.diveUntil = 0.0f;
						}
					} else {
						const Vec tangent = Normalized(a_m.axis.Cross(n), Normalized(Vec{ -n.y, n.x, 0.0f }));
						desired = tangent * (a_m.cruise * a_m.spin) + n * ((a_m.radius - d) * 3.0f) + light->vel;
						steer = 5.0f;
					}
					if (d < 6.0f) {
						a_m.pos = light->pos + n * 6.0f;
					}
				}
				break;
			case State::kLeave:
				desired = a_m.away * (a_m.cruise * 1.4f);
				steer = 2.0f;
				if (a_m.timer > 2.5f) {
					a_m.appear -= a_dt / 1.5f;
				}
				break;
			default:
				break;
			}

			// jerky moth flight: a new random kick every few hundredths of a second
			if (clock >= a_m.jitterAt) {
				a_m.jitter = RandomDir() * (Random(500.0f, 1700.0f) * tuning.speed);
				a_m.jitterAt = clock + Random(0.05f, 0.22f);
			}
			const Vec accel = (desired - a_m.vel) * steer + a_m.jitter;
			a_m.vel += accel * a_dt;
			if (const float speed = a_m.vel.Length(); speed > maxSpeed) {
				a_m.vel *= maxSpeed / speed;
			}
			a_m.pos += a_m.vel * a_dt;
			KeepAboveGround(a_m);
			KeepFromCamera(a_m);
			if (a_m.state != State::kLeave) {
				a_m.appear = std::min(1.0f, a_m.appear + a_dt / 0.4f);
			}
			a_m.flap += a_dt * a_m.flapRate;
			Hear(a_m, Sounds::Sound::kFlutter, kFlutterRange, 3.0f, 7.0f);  // wings heard as it passes close by
		}

		void StepFirefly(Insect& a_f, float a_dt)
		{
			a_f.timer += a_dt;
			const Light* light = a_f.light;
			if (!light && a_f.state != State::kLeave) {
				Leave(a_f);
			}
			Vec   accel;
			const float maxSpeed = 120.0f * tuning.speed;
			switch (a_f.state) {
			case State::kArrive:
			case State::kCircle:
				{
					a_f.state = State::kCircle;
					// a slow wander around the light along a figure of its own
					const float t = clock * a_f.cruise * tuning.speed;
					const auto& s = a_f.seed;
					const float r = a_f.radius;
					const Vec   offset{ r * std::sin(0.31f * t + s[0]) + 0.35f * r * std::sin(0.83f * t + s[3]),
                        r * std::sin(0.27f * t + s[1]) + 0.35f * r * std::sin(0.71f * t + s[4]),
                        a_f.zBias + 0.4f * r * std::sin(0.43f * t + s[2]) + 10.0f * std::sin(1.9f * t + s[5]) };
					const Vec   target = light->pos + offset;
					accel = (target - a_f.pos) * 1.6f - (a_f.vel - light->vel) * 1.5f;
					if ((target - a_f.pos).Length() > 900.0f) {
						Leave(a_f);
					}
				}
				break;
			case State::kLeave:
				accel = (a_f.away * (60.0f * tuning.speed) - a_f.vel) * 1.0f;
				break;
			default:
				break;
			}
			a_f.vel += accel * a_dt;
			if (const float speed = a_f.vel.Length(); speed > maxSpeed) {
				a_f.vel *= maxSpeed / speed;
			}
			a_f.pos += a_f.vel * a_dt;
			KeepAboveGround(a_f);

			// blink: on for a moment (a soft swell), then dark for a while
			a_f.blink += a_dt;
			const float cycle = a_f.blinkOn + a_f.blinkOff;
			if (a_f.blink >= cycle) {
				a_f.blink -= cycle;
				a_f.blinkOn = Random(0.45f, 1.0f);
				a_f.blinkOff = Random(0.6f, 2.2f);
				if (a_f.state == State::kLeave && a_f.timer > 1.0f) {
					a_f.appear = 0.0f;  // went dark for good
				}
			}
			a_f.glow = a_f.blink < a_f.blinkOn ? std::pow(std::sin(kPi * a_f.blink / a_f.blinkOn), 1.5f) : 0.0f;
			if (a_f.state == State::kLeave && a_f.timer > 6.0f) {
				a_f.appear = 0.0f;
			}
			Hear(a_f, Sounds::Sound::kBuzz, kBuzzRange, 5.0f, 10.0f);  // a faint drone as it drifts past
		}

		RE::NiMatrix3 Columns(const Vec& a_x, const Vec& a_y, const Vec& a_z)
		{
			RE::NiMatrix3 m;
			m.entry[0][0] = a_x.x;
			m.entry[1][0] = a_x.y;
			m.entry[2][0] = a_x.z;
			m.entry[0][1] = a_y.x;
			m.entry[1][1] = a_y.y;
			m.entry[2][1] = a_y.z;
			m.entry[0][2] = a_z.x;
			m.entry[1][2] = a_z.y;
			m.entry[2][2] = a_z.z;
			return m;
		}

		// about the Y axis (the moth's body): a wing's tip goes up for positive angles on the right
		RE::NiMatrix3 AboutY(float a_angle)
		{
			const float c = std::cos(a_angle), s = std::sin(a_angle);
			return Columns({ c, 0.0f, -s }, { 0.0f, 1.0f, 0.0f }, { s, 0.0f, c });
		}

		void PoseMoth(Insect& a_m)
		{
			if (const Vec v = a_m.vel; v.Length() > 5.0f) {
				a_m.fwd = Normalized(a_m.fwd + (Normalized(v) - a_m.fwd) * 0.35f, a_m.fwd);
			}
			const Vec f = a_m.fwd;
			Vec       right = Normalized(f.Cross({ 0.0f, 0.0f, 1.0f }), { 1.0f, 0.0f, 0.0f });
			Vec       up = right.Cross(f);
			const float roll = 0.45f * std::sin(clock * 5.0f + a_m.seed[0]) + 0.25f * std::sin(clock * 11.0f + a_m.seed[1]);
			const float c = std::cos(roll), s = std::sin(roll);
			const Vec   r2 = right * c + up * s;
			const Vec   u2 = up * c - right * s;
			auto&       local = a_m.node->local;
			local.translate = a_m.pos;
			local.rotate = Columns(r2, f, u2);
			local.scale = tuning.size * a_m.size * std::max(a_m.appear, 0.0f);
			const float angle = 0.35f + 0.72f * std::sin(a_m.flap);  // -21 .. 61 degrees
			a_m.wingR->local.rotate = AboutY(-angle);
			a_m.wingL->local.rotate = AboutY(angle);
		}

		void PoseFirefly(Insect& a_f)
		{
			Vec z = Normalized(cameraPos - a_f.pos);
			Vec x = Normalized(Vec{ 0.0f, 0.0f, 1.0f }.Cross(z), { 1.0f, 0.0f, 0.0f });
			Vec y = z.Cross(x);
			auto& local = a_f.node->local;
			local.translate = a_f.pos;
			local.rotate = Columns(x, y, z);
			local.scale = tuning.size * a_f.size * (0.15f + 0.85f * a_f.glow);
		}

		void Show(Insect& a_insect, bool a_visible)
		{
			if (a_visible && !a_insect.shown) {
				if (!a_insect.node->parent) {
					container->AttachChild(a_insect.node.get(), true);
				}
				a_insect.node->SetAppCulled(false);
				a_insect.shown = true;
			} else if (!a_visible && a_insect.shown) {
				a_insect.node->SetAppCulled(true);
				a_insect.shown = false;
			}
		}

		void PublishStatus(const char* a_why)
		{
			Status s;
			s.activity = activity;
			s.why = a_why ? a_why : "";
			s.modelLoaded = static_cast<bool>(insectModel);
			for (const auto& light : lights) {
				if (light->kind < Settings::kSources && (light->moths > 0 || light->fireflies > 0)) {
					++s.lights[light->kind];
				}
			}
			s.moths = static_cast<int>(moths.active);
			s.fireflies = static_cast<int>(fireflies.active);
			if (s.why != lastWhy) {
				lastWhy = s.why;
				logs::info("{}", s.why.empty() ? std::string("insects can come out now") : std::format("no new insects: {}", s.why));
			}
			std::scoped_lock guard(status_lock);
			status = std::move(s);
		}
	}

	void Init()
	{
		FindSeasonsOfSkyrim();
		snowRegion = RE::TESDataHandler::GetSingleton()->LookupForm<RE::TESRegion>(kSnowRegion, "Skyrim.esm");
		if (snowRegion) {
			std::size_t outlines = 0;
			if (snowRegion->pointLists) {
				outlines = static_cast<std::size_t>(std::ranges::distance(*snowRegion->pointLists));
			}
			logs::info("cold places: WeatherSnow region found ({} outlines)", outlines);
		} else {
			logs::warn("cold places: the WeatherSnow region ({:08X} in Skyrim.esm) isn't there, so no place counts as cold", kSnowRegion);
		}
		RE::NiPointer<RE::NiNode> loaded;
		if (RE::BSModelDB::Demand(kModel, loaded, RE::BSModelDB::DBTraits::ArgsType{}) != RE::BSResource::ErrorCode::kNone || !loaded) {
			logs::error("couldn't load meshes\\{} (is the whole mod installed?)", kModel);
		} else {
			insectModel = loaded;
			int found = 0;
			for (const auto& child : insectModel->GetChildren()) {
				if (!child) {
					continue;
				}
				const std::string_view name(child->name.c_str());
				for (std::size_t v = 0; v < 2; ++v) {
					if (name == std::format("MothWingL{}", v)) {
						wingTemplatesL[v].reset(child.get());
						++found;
					} else if (name == std::format("MothWingR{}", v)) {
						wingTemplatesR[v].reset(child.get());
						++found;
					}
				}
				if (name == "Firefly") {
					fireflyTemplate.reset(child.get());
					++found;
				}
			}
			logs::info("insect model loaded: {} of 5 shapes", found);
			if (found < 5) {
				insectModel.reset();
			}
		}
		moths.items.resize(kMaxMoths);
		fireflies.items.resize(kMaxFireflies);
		container.reset(RE::NiNode::Create(0));
		container->name = "InsectsAroundLights";
	}

	void Clear()
	{
		nextSeasonLook = 0.0f;  // a loaded game may be in another month
		FreeAll();
		ForgetLights();
		DetachContainer();
	}

	void Update(float a_dt)
	{
		const float dt = std::clamp(a_dt, 0.0f, 0.1f);
		if (dt <= 0.0f) {
			return;
		}
		clock += dt;
		if (const auto revision = Settings::Revision(); revision != tuningRevision) {
			tuningRevision = revision;
			tuning = Settings::Copy();
		}
		Sounds::Update(dt, tuning.enabled && tuning.sounds, tuning.soundVolume);
		const auto player = RE::PlayerCharacter::GetSingleton();
		if (!insectModel || !container || !player || !player->Get3D(false)) {
			return;
		}
		if (!tuning.enabled) {
			if (moths.active + fireflies.active > 0 || !lights.empty()) {
				FreeAll();
				ForgetLights();
				DetachContainer();
			}
			if (clock >= nextScan) {
				nextScan = clock + kScanInterval;
				PublishStatus("the mod is switched off");
			}
			return;
		}

		const char* why = nullptr;
		activity = Activity(player, why);
		if (const auto camera = RE::Main::WorldRootCamera()) {
			cameraPos = camera->world.translate;
		}

		// the lights are looked at four times a second: which there are, which get insects, who comes and goes
		const bool look = clock >= nextScan;
		if (look) {
			nextScan = clock + kScanInterval;
		}
		if (activity <= 0.0f && moths.active + fireflies.active == 0) {
			if (!lights.empty()) {
				ForgetLights();
			}
			if (look) {
				PublishStatus(why);
			}
			return;  // daytime with nothing flying: nothing to do
		}
		if (look) {
			ScanLights();
		}
		TrackLights(dt);
		if (look) {
			CountInsects();
			ChooseLights();
			Populate();
			if (!why && std::ranges::none_of(lights, [](const auto& a_light) { return a_light->wanted; })) {
				why = "no lights near you that get insects";
				if (tuning.noCold && IsCold(player->GetPosition())) {
					why = "a cold place";
				}
			}
			PublishStatus(why);
		}

		if (!AttachContainer(player)) {
			return;
		}

		bool any = false;
		for (auto* pool : { &moths, &fireflies }) {
			if (pool->active == 0) {
				pool->used = 0;
				continue;
			}
			const bool  moth = pool->kind == Kind::kMoth;
			std::size_t last = 0;
			for (std::size_t i = 0; i < pool->used; ++i) {
				auto& insect = pool->items[i];
				if (insect.state == State::kFree) {
					continue;
				}
				if (moth) {
					StepMoth(insect, dt);
				} else {
					StepFirefly(insect, dt);
				}
				if ((insect.state == State::kLeave && insect.appear <= 0.0f) || (insect.pos - cameraPos).SqrLength() > kForget * kForget) {
					Free(*pool, insect);
					continue;
				}
				if (moth) {
					PoseMoth(insect);
					Show(insect, insect.appear > 0.0f);
				} else {
					PoseFirefly(insect);
					Show(insect, insect.glow > 0.02f);
				}
				last = i + 1;
				any = true;
			}
			pool->used = last;
		}
		if (any) {
			RE::NiUpdateData update{};
			container->Update(update);
		}
	}

	Status GetStatus()
	{
		std::scoped_lock guard(status_lock);
		return status;
	}
}
