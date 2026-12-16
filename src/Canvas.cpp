#include "Canvas.h"

#include "Text.h"

namespace pt::canvas
{
	namespace
	{
		using Point = RE::NiPoint3;

		std::string Str(const RE::BSFixedString& a_str) { return a_str.c_str() ? a_str.c_str() : ""; }

		std::string ModelPath(RE::TESObjectREFR* a_ref)
		{
			auto*       base = a_ref ? a_ref->GetObjectReference() : nullptr;
			auto*       model = base ? base->As<RE::TESModel>() : nullptr;
			const char* path = model ? model->GetModel() : nullptr;
			if (!path) {
				return {};
			}
			auto lower = LowerA(path);
			std::ranges::replace(lower, '/', '\\');
			return lower.starts_with("meshes\\") ? lower.substr(7) : lower;
		}

		RE::BSShaderProperty* ShaderOf(RE::BSGeometry* a_geom)
		{
			return a_geom ? netimmerse_cast<RE::BSShaderProperty*>(a_geom->properties[1].get()) : nullptr;
		}

		RE::BSLightingShaderMaterialBase* LitMaterial(RE::BSShaderProperty* a_prop)
		{
			return a_prop && a_prop->material && a_prop->material->GetType() == RE::BSShaderMaterial::Type::kLighting ?
			           static_cast<RE::BSLightingShaderMaterialBase*>(a_prop->material) :
			           nullptr;
		}

		// A glowing material's second picture, what it gives off light with (the lit posters): right after the base class's
		// members, as in F4SE 0.6.23's BSLightingShaderMaterialGlowmap and Real Videos. Null: it doesn't glow.
		RE::NiPointer<RE::NiTexture>* GlowTexture(RE::BSLightingShaderMaterialBase* a_mat)
		{
			return a_mat && a_mat->GetFeature() == RE::BSShaderMaterial::Feature::kGlowmap ?
			           reinterpret_cast<RE::NiPointer<RE::NiTexture>*>(a_mat + 1) :
			           nullptr;
		}

		// The renderer keeps each mesh's draw commands, textures included: after a change, have it make them again (as
		// Real Videos does)
		void Redraw(RE::BSShaderProperty* a_prop)
		{
			using F = RE::BSShaderProperty::EShaderPropertyFlag;
			const bool twoSided = a_prop->flags.all(F::kTwoSided);
			a_prop->SetFlag(F::kTwoSided, !twoSided);
			a_prop->SetFlag(F::kTwoSided, twoSided);
			a_prop->lastRenderPassState = std::numeric_limits<std::int32_t>::max();
		}

		// The game's matrices take a point from the world to the object; their transpose, the other way (as in Playable Pool)
		Point ToWorld(const RE::NiTransform& a_t, const Point& a_p) { return a_t.rotate.Transpose() * (a_p * a_t.scale) + a_t.translate; }
		Point ToLocal(const RE::NiTransform& a_t, const Point& a_p) { return a_t.rotate * (a_p - a_t.translate) / a_t.scale; }

		float HalfToFloat(std::uint16_t a_h)
		{
			const float sign = (a_h & 0x8000) ? -1.0f : 1.0f;
			const int   exp = (a_h >> 10) & 0x1F;
			const int   man = a_h & 0x3FF;
			return sign * (exp == 0 ? std::ldexp(static_cast<float>(man), -24) : std::ldexp(static_cast<float>(man + 1024), exp - 25));
		}

		struct Front
		{
			Shape shape;
			float area{ 0.0f };
		};

		// What of a_geom faces the room. A painting's model hangs on the wall behind it: across is x, up is z, and the front
		// looks along -y (all the game's: their bounds go from y -4 or -5 to 0).
		Front Measure(RE::BSGeometry* a_geom, RE::NiAVObject* a_root)
		{
			Front out;
			auto* tri = a_geom->IsTriShape();
			auto* data = static_cast<RE::BSGraphics::TriShape*>(a_geom->rendererData);
			if (!tri || !data || !data->vertexBuffer || !data->vertexBuffer->data || !data->indexBuffer || !data->indexBuffer->data) {
				return out;
			}
			using Vertex = RE::BSGraphics::Vertex;
			auto                desc = a_geom->vertexDesc;
			const std::uint32_t stride = desc.GetSize();
			const std::uint32_t uvAt = desc.GetAttributeOffset(Vertex::Attribute::VA_TEXCOORD0);
			const bool          full = desc.HasFlag(Vertex::Flags::VF_FULLPREC);
			const std::uint32_t count = tri->numVertices;
			if (!desc.HasFlag(Vertex::Flags::VF_UV) || stride == 0 || uvAt + 4 > stride || (full ? 12u : 6u) > stride || count == 0 ||
				tri->numTriangles > 100000) {
				return out;
			}
			struct V
			{
				Point p;
				float u, v;
			};
			std::vector<V> verts(count);
			const auto*    bytes = static_cast<const std::uint8_t*>(data->vertexBuffer->data);
			for (std::uint32_t i = 0; i < count; ++i) {
				const auto* at = bytes + static_cast<std::size_t>(i) * stride;
				Point       p;
				if (full) {
					float f[3];
					std::memcpy(f, at, sizeof(f));
					p = { f[0], f[1], f[2] };
				} else {
					std::uint16_t h[3];
					std::memcpy(h, at, sizeof(h));
					p = { HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2]) };
				}
				std::uint16_t uv[2];
				std::memcpy(uv, at + uvAt, sizeof(uv));
				verts[i] = { ToLocal(a_root->world, ToWorld(a_geom->world, p)), HalfToFloat(uv[0]), HalfToFloat(uv[1]) };
			}

			// the triangles that face the room (the visible side follows the right-hand rule), and how the texture runs
			// across them: position as a straight-line function of u and v, over their area
			const auto* index = static_cast<const std::uint16_t*>(data->indexBuffer->data);
			float       x0 = FLT_MAX, x1 = -FLT_MAX, z0 = FLT_MAX, z1 = -FLT_MAX;
			float       u0 = FLT_MAX, u1 = -FLT_MAX, v0 = FLT_MAX, v1 = -FLT_MAX;
			double      dxdu = 0, dxdv = 0, dzdu = 0, dzdv = 0;
			for (std::uint32_t t = 0; t < tri->numTriangles; ++t) {
				const std::uint16_t i[3]{ index[t * 3], index[t * 3 + 1], index[t * 3 + 2] };
				if (i[0] >= count || i[1] >= count || i[2] >= count) {
					return {};
				}
				const auto &a = verts[i[0]], &b = verts[i[1]], &c = verts[i[2]];
				const auto  n = (b.p - a.p).Cross(c.p - a.p);
				const float len = n.Length();
				if (len < 1e-5f || n.y > -0.8f * len) {
					continue;
				}
				const float area = len * 0.5f;
				const float bu = b.u - a.u, bv = b.v - a.v, cu = c.u - a.u, cv = c.v - a.v;
				const float det = bu * cv - cu * bv;
				if (std::abs(det) < 1e-9f) {
					continue;
				}
				const auto bp = b.p - a.p, cp = c.p - a.p;
				dxdu += area * (bp.x * cv - cp.x * bv) / det;
				dxdv += area * (cp.x * bu - bp.x * cu) / det;
				dzdu += area * (bp.z * cv - cp.z * bv) / det;
				dzdv += area * (cp.z * bu - bp.z * cu) / det;
				out.area += area;
				for (const auto* v : { &a, &b, &c }) {
					x0 = std::min(x0, v->p.x);
					x1 = std::max(x1, v->p.x);
					z0 = std::min(z0, v->p.z);
					z1 = std::max(z1, v->p.z);
					u0 = std::min(u0, v->u);
					u1 = std::max(u1, v->u);
					v0 = std::min(v0, v->v);
					v1 = std::max(v1, v->v);
				}
			}
			if (out.area <= 0.0f || x1 - x0 < 1.0f || z1 - z0 < 1.0f || u1 - u0 < 1e-3f || v1 - v0 < 1e-3f) {
				return {};
			}
			auto& s = out.shape;
			s.aspect = (x1 - x0) / (z1 - z0);
			s.units = std::max(x1 - x0, z1 - z0) * a_root->world.scale;
			s.u0 = u0;
			s.v0 = v0;
			s.u1 = u1;
			s.v1 = v1;
			// looking along +y with z up, right is +x; a picture's rows go down, -z
			s.sideways = std::abs(dxdv) > std::abs(dxdu);
			s.flipU = s.sideways ? dzdu > 0 : dxdu < 0;
			s.flipV = s.sideways ? dxdv < 0 : dzdv > 0;
			return out;
		}

		void Collect(RE::NiAVObject* a_obj, std::vector<RE::BSGeometry*>& a_out, int a_depth = 0)
		{
			if (!a_obj || a_depth > 32) {
				return;
			}
			if (auto* geom = a_obj->IsGeometry()) {
				a_out.push_back(geom);
			} else if (auto* node = a_obj->IsNode()) {
				for (auto& child : node->children) {
					Collect(child.get(), a_out, a_depth + 1);
				}
			}
		}

		struct Extent
		{
			Point lo{ FLT_MAX, FLT_MAX, FLT_MAX }, hi{ -FLT_MAX, -FLT_MAX, -FLT_MAX };
		};

		// a_box, made to hold a_geom too: every point of it, in a_root's own space
		void Stretch(Extent& a_box, RE::BSGeometry* a_geom, RE::NiAVObject* a_root)
		{
			using Vertex = RE::BSGraphics::Vertex;
			auto* tri = a_geom->IsTriShape();
			auto* data = static_cast<RE::BSGraphics::TriShape*>(a_geom->rendererData);
			if (!tri || !data || !data->vertexBuffer || !data->vertexBuffer->data) {
				return;
			}
			auto                desc = a_geom->vertexDesc;
			const std::uint32_t stride = desc.GetSize();
			const bool          full = desc.HasFlag(Vertex::Flags::VF_FULLPREC);
			if ((full ? 12u : 6u) > stride) {
				return;
			}
			const auto* bytes = static_cast<const std::uint8_t*>(data->vertexBuffer->data);
			for (std::uint32_t i = 0; i < tri->numVertices; ++i) {
				const auto* at = bytes + static_cast<std::size_t>(i) * stride;
				Point       p;
				if (full) {
					float f[3];
					std::memcpy(f, at, sizeof(f));
					p = { f[0], f[1], f[2] };
				} else {
					std::uint16_t h[3];
					std::memcpy(h, at, sizeof(h));
					p = { HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2]) };
				}
				p = ToLocal(a_root->world, ToWorld(a_geom->world, p));
				a_box.lo = { std::min(a_box.lo.x, p.x), std::min(a_box.lo.y, p.y), std::min(a_box.lo.z, p.z) };
				a_box.hi = { std::max(a_box.hi.x, p.x), std::max(a_box.hi.y, p.y), std::max(a_box.hi.z, p.z) };
			}
		}

		bool IsSRGB(RE::NiTexture* a_tex)
		{
			auto* rt = a_tex ? a_tex->rendererTexture : nullptr;
			if (!rt || !rt->srView) {
				return a_tex && a_tex->isSRGB;
			}
			D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
			reinterpret_cast<ID3D11ShaderResourceView*>(rt->srView)->GetDesc(&desc);
			switch (desc.Format) {
			case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
			case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
			case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
			case DXGI_FORMAT_BC1_UNORM_SRGB:
			case DXGI_FORMAT_BC2_UNORM_SRGB:
			case DXGI_FORMAT_BC3_UNORM_SRGB:
			case DXGI_FORMAT_BC7_UNORM_SRGB:
				return true;
			default:
				return false;
			}
		}

		// Every loaded cell: the interior, or the loaded outside ones and the worldspace's persistent objects
		template <class F>
		void ForEachLoadedCell(F&& a_fn)
		{
			auto* tes = RE::TES::GetSingleton();
			auto* player = RE::PlayerCharacter::GetSingleton();
			std::vector<RE::TESObjectCELL*> seen;
			const auto visit = [&](RE::TESObjectCELL* a_cell) {
				if (a_cell && std::ranges::find(seen, a_cell) == seen.end()) {
					seen.push_back(a_cell);
					a_fn(a_cell);
				}
			};
			visit(player ? player->GetParentCell() : nullptr);
			if (!tes) {
				return;
			}
			if (tes->interiorCell) {
				visit(tes->interiorCell);
				return;
			}
			if (auto* grid = tes->gridCells; grid && grid->gridCell) {
				const auto dim = std::min<std::uint32_t>(grid->dimension, 15);
				for (std::uint32_t i = 0; i < dim * dim; ++i) {
					if (auto* cell = grid->gridCell[i].cell; cell && cell->IsAttached()) {
						visit(cell);
					}
				}
			}
			if (tes->worldSpace) {
				visit(tes->worldSpace->persistentCell);
			}
		}

		// ---- placeholders
		std::array<RE::NiPointer<RE::NiTexture>, kSlots> g_slots;

		RE::NiPointer<RE::NiTexture> LoadTexture(const std::string& a_path)
		{
			if (REX::FModule::IsRuntimeOG()) {
				// F4SE 0.6.23's LoadTextureByPath: it comes back with a reference on it
				using func_t = void (*)(const char*, bool, RE::NiTexture*&, std::int32_t, std::uint64_t, std::uint64_t);
				static REL::Relocation<func_t> func{ REL::Offset(0x027D61F0) };
				RE::NiTexture*                 raw = nullptr;
				func(a_path.c_str(), true, raw, 0, 0, 0);
				RE::NiPointer<RE::NiTexture> tex(raw);
				if (raw) {
					raw->DecRefCount();
				}
				return tex;
			}
			RE::NiPointer<RE::NiTexture> out;
			auto*                        set = RE::BSShaderTextureSet::CreateObject();
			if (!set) {
				return out;
			}
			RE::NiPointer<RE::BSShaderTextureSet> hold(set);
			// by vtable slot, as Real Videos: SetTextureFilename 0x2C, GetTexture(type, out, srgb) 0x2B
			auto** vtbl = *reinterpret_cast<void***>(set);
			using set_t = void (*)(RE::BSTextureSet*, std::uint32_t, const char*);
			using get_t = void (*)(RE::BSTextureSet*, std::uint32_t, RE::NiPointer<RE::NiTexture>*, bool);
			reinterpret_cast<set_t>(vtbl[0x2C])(set, 0, a_path.c_str());
			reinterpret_cast<get_t>(vtbl[0x2B])(set, 0, &out, false);
			return out;
		}
	}

	bool IsPainting(RE::TESObjectREFR* a_ref)
	{
		const auto path = ModelPath(a_ref);
		if (path.starts_with("picturethis\\")) {
			return true;  // (tools/make_nif.py)
		}
		if (!path.starts_with("setdressing\\") || path.find("dest.nif") != std::string::npos) {
			return false;
		}
		for (const auto* start : { "setdressing\\concmuseum\\pictureframe", "setdressing\\concmuseum\\pictureabstract",
				 "setdressing\\playerhouse\\pictureframemodern", "setdressing\\playerhouse_ruin\\pictureframemodern" }) {
			if (path.starts_with(start)) {
				return true;
			}
		}
		return false;
	}

	RE::NiPointer<RE::TESObjectREFR> Aimed(float a_reach)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* camera = RE::PlayerCamera::GetSingleton();
		if (!player || !camera || !camera->cameraRoot) {
			return {};
		}
		const auto  eye = camera->cameraRoot->world.translate;
		const float pitch = player->data.angle.x, yaw = player->data.angle.z;
		const Point dir{ std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), -std::sin(pitch) };

		RE::NiPointer<RE::TESObjectREFR> best;
		float                            bestAt = a_reach + eye.GetDistance(player->GetPosition() + Point{ 0.0f, 0.0f, 110.0f });  // (third person: the camera's further back)
		ForEachLoadedCell([&](RE::TESObjectCELL* a_cell) {
			a_cell->ForEachReferenceInRange(eye, a_reach + 1000.0f, [&](RE::TESObjectREFR* a_ref) {
				constexpr auto next = RE::BSContainer::ForEachResult::kContinue;
				if (!a_ref || a_ref->IsActor() || a_ref->IsDeleted() || a_ref->IsDisabled() || !IsPainting(a_ref)) {
					return next;
				}
				auto* root = a_ref->Get3D();
				auto* base = a_ref->GetObjectReference();
				if (!root || !base || !base->IsBoundObject()) {
					return next;
				}
				// the view's line in the painting's own space, where its front is the flat y = front, looking along -y: only
				// from in front, so never one on the far side of the wall
				const auto& lo = static_cast<RE::TESBoundObject*>(base)->boundData.boundMin;
				const auto& hi = static_cast<RE::TESBoundObject*>(base)->boundData.boundMax;
				const auto  o = ToLocal(root->world, eye);
				const auto  d = root->world.rotate * dir;
				const float front = static_cast<float>(lo.y);
				if (o.y >= front || d.y <= 1e-4f) {
					return next;
				}
				const float t = (front - o.y) / d.y;
				const float at = t * root->world.scale;
				const auto  hit = o + d * t;
				constexpr float slack = 3.0f;
				if (at < bestAt && hit.x >= lo.x - slack && hit.x <= hi.x + slack && hit.z >= lo.z - slack && hit.z <= hi.z + slack) {
					bestAt = at;
					best.reset(a_ref);
				}
				return next;
			});
		});
		return best;
	}

	std::optional<std::array<RE::NiPoint3, 8>> Corners(RE::TESObjectREFR* a_ref)
	{
		auto* root = a_ref ? a_ref->Get3D() : nullptr;
		auto* base = root ? a_ref->GetObjectReference() : nullptr;
		if (!base || !base->IsBoundObject()) {
			return std::nullopt;
		}
		static std::map<std::string, Extent> known;  // (the same for every one of a model)
		auto [it, fresh] = known.try_emplace(ModelPath(a_ref));
		auto& box = it->second;
		if (fresh) {
			std::vector<RE::BSGeometry*> all;
			Collect(root, all);
			for (auto* geom : all) {
				if (LitMaterial(ShaderOf(geom))) {
					Stretch(box, geom, root);
				}
			}
			const auto& lo = static_cast<RE::TESBoundObject*>(base)->boundData.boundMin;
			const auto& hi = static_cast<RE::TESBoundObject*>(base)->boundData.boundMax;
			log::info("{}: from {:.1f} {:.1f} {:.1f} to {:.1f} {:.1f} {:.1f} (its record: {} {} {} to {} {} {})", it->first, box.lo.x, box.lo.y, box.lo.z,
				box.hi.x, box.hi.y, box.hi.z, lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
			if (box.lo.x >= box.hi.x || box.lo.z >= box.hi.z) {
				box.lo = { static_cast<float>(lo.x), static_cast<float>(lo.y), static_cast<float>(lo.z) };
				box.hi = { static_cast<float>(hi.x), static_cast<float>(hi.y), static_cast<float>(hi.z) };
			}
		}
		constexpr float          kRoom = 0.75f;
		std::array<Point, 8> out;
		for (std::size_t i = 0; i < out.size(); ++i) {
			out[i] = ToWorld(root->world, { i & 1 ? box.hi.x + kRoom : box.lo.x - kRoom, i & 2 ? box.hi.y : box.lo.y, i & 4 ? box.hi.z + kRoom : box.lo.z - kRoom });
		}
		return out;
	}

	std::optional<Found> Find(RE::TESObjectREFR* a_ref, const RE::BSGeometry* a_not)
	{
		auto* root = a_ref ? a_ref->Get3D() : nullptr;
		if (!root) {
			return std::nullopt;
		}
		std::vector<RE::BSGeometry*> all;
		Collect(root, all);

		// the canvas: in our own models it's called so; in the game's, its texture is one of the game's canvases or paintings (the frame has its own). With none by name (a
		// retexture that renamed them), whatever shows the most to the room
		RE::BSGeometry* pick = nullptr;
		Front           front;
		bool            named = false;
		std::string     texture;
		for (auto* geom : all) {
			auto* mat = geom != a_not ? LitMaterial(ShaderOf(geom)) : nullptr;
			if (!mat) {
				continue;
			}
			const auto name = mat->diffuseTexture ? LowerA(std::string(mat->diffuseTexture->GetName())) : std::string();
			const bool isCanvas = Str(geom->name).starts_with("PictureThisCanvas") || name.find("paintingcanvas") != std::string::npos || name.find("paintingsgeneric") != std::string::npos ||
			                      name.find("picturethis") != std::string::npos;
			const auto m = Measure(geom, root);
			if (m.area > 0.0f && (isCanvas > named || (isCanvas == named && m.area > front.area))) {
				pick = geom;
				front = m;
				named = isCanvas;
				texture = name;
			}
		}
		if (!pick) {
			static std::set<std::string> told;
			if (told.insert(ModelPath(a_ref)).second) {
				log::warn("{}: no canvas found ({} shapes)", ModelPath(a_ref), all.size());
			}
			return std::nullopt;
		}
		Found found;
		found.root.reset(root);
		found.geometry.reset(pick);
		found.shape = front.shape;
		found.srgb = IsSRGB(LitMaterial(ShaderOf(pick))->diffuseTexture.get());
		static std::set<std::string> told;
		if (told.insert(ModelPath(a_ref)).second) {
			const auto& s = front.shape;
			log::info("{}: canvas '{}' ({}{}), shape {:.3f}, texture u {:.3f}-{:.3f} v {:.3f}-{:.3f}{}{}{}, {}", ModelPath(a_ref), Str(pick->name),
				texture, named ? "" : ", a guess", s.aspect, s.u0, s.u1, s.v0, s.v1, s.sideways ? ", sideways" : "", s.flipU ? ", u flipped" : "",
				s.flipV ? ", v flipped" : "", found.srgb ? "srgb" : "linear");
		}
		return found;
	}

	std::vector<Found> Cloths(RE::TESObjectREFR* a_ref, const RE::BSGeometry* a_frame, bool a_front)
	{
		std::vector<Found> out;
		auto*              root = a_ref ? a_ref->Get3D() : nullptr;
		const auto         front = root ? Find(a_ref, a_frame) : std::nullopt;
		if (!front) {
			return out;
		}
		std::vector<RE::BSGeometry*> all;
		Collect(root, all);
		for (auto* geom : all) {
			auto* mat = geom != a_frame ? LitMaterial(ShaderOf(geom)) : nullptr;
			if (!mat || !mat->diffuseTexture) {
				continue;
			}
			if (geom == front->geometry.get()) {
				if (!a_front) {
					continue;
				}
			} else {
				const auto name = LowerA(std::string(mat->diffuseTexture->GetName()));
				if (name.find("paintingcanvas") == std::string::npos && name.find("whitecanvas") == std::string::npos) {
					continue;
				}
			}
			Found found;  // (its texture as it lies: it's going to be one colour)
			found.root.reset(root);
			found.geometry.reset(geom);
			found.srgb = IsSRGB(mat->diffuseTexture.get());
			out.push_back(std::move(found));
		}
		return out;
	}

	std::optional<Found> FindFrame(RE::TESObjectREFR* a_ref, frames::Kind& a_kind)
	{
		auto* root = a_ref ? a_ref->Get3D() : nullptr;
		if (!root) {
			return std::nullopt;
		}
		std::vector<RE::BSGeometry*> all;
		Collect(root, all);
		for (auto* geom : all) {
			auto* mat = LitMaterial(ShaderOf(geom));
			if (!mat || !mat->diffuseTexture) {
				continue;
			}
			a_kind = frames::KindOf(LowerA(std::string(mat->diffuseTexture->GetName())));
			if (a_kind != frames::Kind::kNone) {
				Found found;  // (its texture as it lies: the other finishes are laid out the same)
				found.root.reset(root);
				found.geometry.reset(geom);
				found.srgb = IsSRGB(mat->diffuseTexture.get());
				return found;
			}
		}
		return std::nullopt;
	}

	void Redrawn(RE::NiAVObject* a_root)
	{
		std::vector<RE::BSGeometry*> all;
		Collect(a_root, all);
		for (auto* geom : all) {
			if (auto* prop = ShaderOf(geom)) {
				Redraw(prop);
			}
		}
	}

	void Bind(Binding& a_binding, const Found& a_found, RE::NiTexture* a_texture)
	{
		Unbind(a_binding);
		auto* prop = ShaderOf(a_found.geometry.get());
		if (!LitMaterial(prop) || !a_texture) {
			return;
		}
		prop->SetMaterial(prop->material, true);  // its own copy: every other painting of the model keeps its own
		auto* mat = LitMaterial(prop);
		if (!mat) {
			return;
		}
		mat->IncRef();
		a_binding.root = a_found.root;
		a_binding.geometry = a_found.geometry;
		a_binding.material = mat;
		a_binding.original = mat->diffuseTexture;
		a_binding.texture.reset(a_texture);
		mat->diffuseTexture.reset(a_texture);
		if (auto* glow = GlowTexture(mat)) {
			a_binding.glows = true;
			a_binding.originalGlow = *glow;
			glow->reset(a_texture);
		}

		// the shader does uv * scale + offset: the canvas's part of the texture becomes the whole of it
		const auto& s = a_found.shape;
		const float su = 1.0f / (s.u1 - s.u0), sv = 1.0f / (s.v1 - s.v0);
		const RE::NiPoint2 scale{ s.flipU ? -su : su, s.flipV ? -sv : sv };
		const RE::NiPoint2 offset{ s.flipU ? s.u1 * su : -s.u0 * su, s.flipV ? s.v1 * sv : -s.v0 * sv };
		for (int i = 0; i < 2; ++i) {
			a_binding.offset[i] = mat->texCoordOffset[i];
			a_binding.scale[i] = mat->texCoordScale[i];
			mat->texCoordOffset[i] = offset;
			mat->texCoordScale[i] = scale;
		}
		Redraw(prop);
		a_binding.bound = true;
	}

	void Unbind(Binding& a_binding)
	{
		if (a_binding.bound) {
			auto* prop = ShaderOf(a_binding.geometry.get());
			if (prop && prop->material == a_binding.material) {
				auto* mat = static_cast<RE::BSLightingShaderMaterialBase*>(a_binding.material);
				mat->diffuseTexture = a_binding.original;
				if (auto* glow = GlowTexture(mat); glow && a_binding.glows) {
					*glow = a_binding.originalGlow;
				}
				for (int i = 0; i < 2; ++i) {
					mat->texCoordOffset[i] = a_binding.offset[i];
					mat->texCoordScale[i] = a_binding.scale[i];
				}
				Redraw(prop);
			}
			(void)a_binding.material->DecRef();
		}
		a_binding = {};
	}

	bool Intact(const Binding& a_binding, RE::TESObjectREFR* a_ref)
	{
		if (!a_binding.bound || a_ref->Get3D() != a_binding.root.get()) {
			return false;
		}
		auto* prop = ShaderOf(a_binding.geometry.get());
		return prop && prop->material == a_binding.material &&
		       static_cast<RE::BSLightingShaderMaterialBase*>(a_binding.material)->diffuseTexture.get() == a_binding.texture.get();
	}

	void LoadSlots()
	{
		int ready = 0;
		for (int i = 0; i < kSlots; ++i) {
			if (!g_slots[i]) {
				g_slots[i] = LoadTexture(std::format("Textures\\PictureThis\\slot{:03}.dds", i));
			}
			ready += IsPlaceholder(g_slots[i].get());
		}
		log::info("placeholder textures: {} of {} ready", ready, kSlots);
		if (!g_slots[0]) {
			log::error("Textures\\PictureThis isn't installed: pictures can't be shown");
		}
	}

	RE::NiPointer<RE::NiTexture> SlotTexture(int a_slot) { return g_slots[a_slot]; }

	bool IsPlaceholder(RE::NiTexture* a_texture)
	{
		const auto* rt = a_texture ? a_texture->rendererTexture : nullptr;
		return rt && rt->header.width == 4 && rt->header.height == 8;
	}
}
