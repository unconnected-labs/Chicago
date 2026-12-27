# dumps the zones. run like godot_export.gd, copy without autoloads, and rip
# _activate() out of Scenes/Map/Tools/transition_zone.gd or its values dont load:
#   OUT=<out> godot3 --path <copy> -s tool/godot_export_game.gd
# then copy <out>/zones into .chicago_export/
extends SceneTree

const KEEP = ["water_main.gd"]
var out_dir
var textures = []
var tex_ids = {}
var materials = []
var mat_ids = {}
var surfaces = []
var surf_ids = {}
var instances = []
var lights = []
var skipped = {}
var env
var sky_light

func strip(n):
	var s = n.get_script()
	if s and not (s.resource_path.get_file() in KEEP): n.set_script(null)
	for c in n.get_children(): strip(c)

func reset():
	flips.clear()
	textures = []
	tex_ids = {}
	materials = []
	mat_ids = {}
	surfaces = []
	surf_ids = {}
	instances = []

func texture_id(t):
	if t == null: return -1
	var key = t.get_instance_id()
	if tex_ids.has(key): return tex_ids[key]
	var img = t.get_data()
	if img == null:
		print("NOIMAGE ", t)
		return -1
	img = img.duplicate()
	if img.is_compressed(): img.decompress()
	img.clear_mipmaps()
	var id = textures.size()
	img.save_png(out_dir + "/t%d.png" % id)
	var flags = t.flags if "flags" in t else t.get_flags()
	textures.append(flags)
	tex_ids[key] = id
	return id

func color(f, c):
	f.store_float(c.r); f.store_float(c.g); f.store_float(c.b); f.store_float(c.a)

func material_id(m):
	var key = m.get_instance_id() if m else 0
	if mat_ids.has(key): return mat_ids[key]
	var d = {"kind": "default", "params": {}}
	if m is SpatialMaterial:
		d.kind = "spatial"
		var p = d.params
		p.albedo = m.albedo_color
		p.albedo_texture = texture_id(m.albedo_texture)
		p.uv1_scale = m.uv1_scale
		p.uv1_offset = m.uv1_offset
		p.triplanar = float(m.uv1_triplanar)
		p.world_triplanar = float(m.uv1_triplanar and m.flags_world_triplanar)
		p.sharpness = m.uv1_triplanar_sharpness
		p.transparent = float(m.flags_transparent)
		p.scissor = m.params_alpha_scissor_threshold if m.params_use_alpha_scissor else 0.0
		p.cull = float(m.params_cull_mode)
		p.blend = float(m.params_blend_mode)
		p.unshaded = float(m.flags_unshaded)
		p.billboard = float(m.params_billboard_mode)
		p.roughness = m.roughness
		p.metallic = m.metallic
		p.specular = m.metallic_specular
		p.diffuse_mode = float(m.params_diffuse_mode)
		p.specular_mode = float(m.params_specular_mode)
		p.vertex_color = float(m.vertex_color_use_as_albedo)
		p.depth_draw = float(m.params_depth_draw_mode)
		p.priority = float(m.render_priority)
		if m.emission_enabled:
			p.emission = m.emission * m.emission_energy
	elif m is ShaderMaterial:
		var path = m.shader.resource_path
		var code = m.shader.code
		if "wobble_amt" in code: d.kind = "wobble"
		elif "gersner_wave_a" in code: d.kind = "water"
		elif "scroll_speed" in code and "threshold" in code: d.kind = "waterfall"
		elif "color_a" in code and "color_b" in code: d.kind = "pulse"
		elif "uv_offset_texture" in code: d.kind = "flag"
		else:
			d.kind = "other"
			print("OTHERSHADER ", path, "\n", code)
		for info in VisualServer.shader_get_param_list(m.shader.get_rid()):
			var v = m.get_shader_param(info.name)
			if v == null: continue
			if v is Texture: v = texture_id(v)
			d.params[info.name] = v
	var id = materials.size()
	materials.append(d)
	mat_ids[key] = id
	return id

func surface_id(mesh, i):
	var key = str(mesh.get_instance_id()) + ":" + str(i)
	if surf_ids.has(key): return surf_ids[key]
	var prim = mesh.surface_get_primitive_type(i) if mesh is ArrayMesh else Mesh.PRIMITIVE_TRIANGLES
	var a = mesh.surface_get_arrays(i)
	var id = -1
	if prim == Mesh.PRIMITIVE_TRIANGLES and a[Mesh.ARRAY_VERTEX] != null:
		id = surfaces.size()
		surfaces.append(a)
	else:
		skipped["primitive"] = skipped.get("primitive", 0) + 1
	surf_ids[key] = id
	return id

func add_mesh(mesh, xf, override, overrides):
	for i in mesh.get_surface_count():
		var s = surface_id(mesh, i)
		if s < 0: continue
		var m = override
		if not m and overrides and i < overrides.size(): m = overrides[i]
		if not m: m = mesh.surface_get_material(i)
		# live-rendered UI, such as the sign bubbles: the game draws those
		if m is SpatialMaterial and m.albedo_texture is ViewportTexture: continue
		instances.append([mirrored(s, xf), material_id(m), xf])

# Godot turns the culling round for a mirrored transform
var flips = {}
func mirrored(s, xf):
	if xf.basis.determinant() >= 0: return s
	if not flips.has(s):
		var a = surfaces[s].duplicate()
		var index = a[Mesh.ARRAY_INDEX]
		var turned = PoolIntArray()
		var count = index.size() if index != null else a[Mesh.ARRAY_VERTEX].size()
		for i in range(0, count, 3):
			for k in [0, 2, 1]: turned.append(index[i + k] if index != null else i + k)
		a[Mesh.ARRAY_INDEX] = turned
		flips[s] = surfaces.size()
		surfaces.append(a)
	return flips[s]

func sprite(n, xf):
	var t = n.texture
	if t == null: return
	var w = t.get_width() * n.pixel_size
	var h = t.get_height() * n.pixel_size
	var o = Vector2(n.offset.x, n.offset.y) * n.pixel_size
	if not n.centered: o += Vector2(w, h) * 0.5
	var u0 = 1.0 if n.flip_h else 0.0
	var v0 = 1.0 if n.flip_v else 0.0
	var corners = [Vector2(-0.5, 0.5), Vector2(0.5, 0.5), Vector2(0.5, -0.5), Vector2(-0.5, -0.5)]
	var uvs = [Vector2(u0, v0), Vector2(1.0 - u0, v0), Vector2(1.0 - u0, 1.0 - v0), Vector2(u0, 1.0 - v0)]
	var p = PoolVector3Array()
	var nr = PoolVector3Array()
	var uv = PoolVector2Array()
	for i in 4:
		p.append(Vector3(corners[i].x * w + o.x, corners[i].y * h + o.y, 0.0))
		nr.append(Vector3(0, 0, 1))
		uv.append(uvs[i])
	var a = []
	a.resize(Mesh.ARRAY_MAX)
	a[Mesh.ARRAY_VERTEX] = p
	a[Mesh.ARRAY_NORMAL] = nr
	a[Mesh.ARRAY_TEX_UV] = uv
	a[Mesh.ARRAY_INDEX] = PoolIntArray([0, 1, 2, 0, 2, 3])
	# a glow (alpha_cut: opaque pre-pass, turning about Y) is soft and blends
	var soft = n is Sprite3D and n.alpha_cut == 2 and n.billboard == 2
	var key = "sprite" + str(t.get_instance_id()) + str(n.modulate) + str(soft)
	if not mat_ids.has(key):
		mat_ids[key] = materials.size()
		materials.append({"kind": "spatial", "params": {"albedo": n.modulate, "albedo_texture": texture_id(t),
			"uv1_scale": Vector3(1, 1, 1), "transparent": 1.0, "depth_draw": 2.0 if soft else 3.0, "cull": 2.0,
			"unshaded": 0.0 if n.shaded else 1.0, "billboard": float(n.billboard != 0), "scissor": 0.0 if soft else 0.5}})
	surfaces.append(a)
	instances.append([surfaces.size() - 1, mat_ids[key], xf])

func walk(n):
	if (n is Spatial or n is CanvasItem) and not n.visible: return
	if n is Viewport: return
	if n is MeshInstance and n.mesh:
		var o = []
		for i in n.get_surface_material_count(): o.append(n.get_surface_material(i))
		add_mesh(n.mesh, n.global_transform, n.material_override, o)
	elif n is MultiMeshInstance and n.multimesh:
		var mm = n.multimesh
		var count = mm.visible_instance_count if mm.visible_instance_count >= 0 else mm.instance_count
		for i in count:
			var at = mm.get_instance_transform(i)
			var cleared = false
			if n.is_in_group("mm"):
				for r in removers:
					if (at.origin + n.global_transform.origin).distance_to(r[0].global_transform.origin) < r[1]: cleared = true
			if not cleared:
				add_mesh(mm.mesh, n.global_transform * at, n.material_override, null)
	elif n is GridMap:
		var list = n.get_meshes()
		for i in range(0, list.size(), 2):
			add_mesh(list[i + 1], n.global_transform * list[i], null, null)
	elif n is Sprite3D:
		sprite(n, n.global_transform)
	for c in n.get_children(): walk(c)

func save_pack(dir):
	Directory.new().make_dir_recursive(dir)
	var f = File.new()
	f.open(dir + "/world.bin", File.WRITE)
	f.store_32(0x31574843)
	store_xf(f, Transform())
	f.store_float(50.0); f.store_float(0.05); f.store_float(8192.0)
	var sky = texture_id(env.background_sky.panorama)
	f.store_32(sky)
	for p in ["background_mode", "background_energy", "ambient_light_energy", "ambient_light_sky_contribution",
			"fog_enabled", "fog_depth_enabled", "fog_depth_begin", "fog_depth_end", "fog_depth_curve",
			"fog_height_enabled", "fog_height_min", "fog_height_max", "fog_height_curve",
			"fog_sun_amount", "fog_transmit_enabled", "fog_transmit_curve",
			"glow_enabled", "glow_intensity", "glow_strength", "glow_bloom", "glow_blend_mode", "glow_hdr_threshold",
			"glow_hdr_scale", "glow_hdr_luminance_cap", "glow_bicubic_upscale",
			"glow_levels/1", "glow_levels/2", "glow_levels/3", "glow_levels/4", "glow_levels/5", "glow_levels/6", "glow_levels/7",
			"tonemap_mode", "tonemap_exposure", "tonemap_white", "adjustment_enabled", "ssao_enabled"]:
		var v = float(env.get(p))
		f.store_float(v)
	for c in [env.background_color, env.ambient_light_color, env.fog_color, env.fog_sun_color]:
		color(f, c)
	f.store_32(lights.size())
	for l in lights:
		var d = l.global_transform.basis.z.normalized()
		f.store_float(d.x); f.store_float(d.y); f.store_float(d.z)
		color(f, l.light_color)
		f.store_float(l.light_energy); f.store_float(float(l.light_negative)); f.store_float(l.light_specular)
	f.store_32(textures.size())
	for flags in textures: f.store_32(flags)
	f.store_32(materials.size())
	for m in materials:
		f.store_pascal_string(m.kind)
		f.store_32(m.params.size())
		for k in m.params:
			var v = m.params[k]
			var a
			if v is Color: a = [v.r, v.g, v.b, v.a]
			elif v is Vector3: a = [v.x, v.y, v.z]
			elif v is Vector2: a = [v.x, v.y]
			elif v is Plane: a = [v.x, v.y, v.z, v.d]
			elif v is Quat: a = [v.x, v.y, v.z, v.w]
			else: a = [float(v)]
			f.store_pascal_string(k)
			f.store_32(a.size())
			for x in a: f.store_float(x)
	f.store_32(surfaces.size())
	for a in surfaces:
		var pos = a[Mesh.ARRAY_VERTEX]
		var nrm = a[Mesh.ARRAY_NORMAL]
		var uv = a[Mesh.ARRAY_TEX_UV]
		var index = a[Mesh.ARRAY_INDEX]
		var col = a[Mesh.ARRAY_COLOR]
		f.store_32(pos.size())
		for i in pos.size():
			var n = nrm[i] if nrm else Vector3.UP
			var t = uv[i] if uv else Vector2()
			f.store_float(pos[i].x); f.store_float(pos[i].y); f.store_float(pos[i].z)
			f.store_float(n.x); f.store_float(n.y); f.store_float(n.z)
			f.store_float(t.x); f.store_float(t.y)
			f.store_32(col[i].to_abgr32() if col else 0xffffffff)
		if index:
			f.store_32(index.size())
			for i in index: f.store_32(i)
		else:
			f.store_32(pos.size())
			for i in pos.size(): f.store_32(i)
	f.store_32(instances.size())
	for i in instances:
		f.store_32(i[0]); f.store_32(i[1])
		store_xf(f, i[2])
	f.close()

func store_xf(f, t):
	for v in [t.basis.x, t.basis.y, t.basis.z, t.origin]:
		f.store_float(v.x); f.store_float(v.y); f.store_float(v.z)

# --- zones -----------------------------------------------------------------

var marks = []
var removers = []  # multimesh_remover.gd: no grass within its radius
const SHOPS = {"npc_sell": "sell", "npc_sell_small": "sell_alt", "npc_general": "general_shop",
	"npc_main": "progression_shop", "npc_boat": "boat", "questboard": "quest_board",
	"vending_machine": "vending", "spectral_shop": "spectral"}

# script properties have to be read before the scripts are stripped
var chalks = 0
func collect(n):
	var s = n.get_script()
	var file = s.resource_path.get_file() if s else ""
	# the quest board's "!" is only up while a reward waits: drawn by the game
	if file == "questboard_popup.gd":
		marks.append({"node": n, "type": "popup", "size": n.pixel_size, "height": n.offset.y})
		n.visible = false
	if file == "transition_zone.gd":
		marks.append({"node": n, "type": "exit", "zone": n.zone_id, "spawn": n.spawn_id, "cash": n.cash_require, "text": n.text})
	elif "entrance_id" in n:
		marks.append({"node": n, "type": "spawn", "id": n.entrance_id})
	elif file == "fish_zone.gd":
		marks.append({"node": n, "type": "fish", "fish": n.fish_type, "boost": n.chance_boost, "junk": n.junk_mult,
			"quality": n.quality_boost, "alt": n.alt_type, "alt_chance": n.alt_chance, "lock": n.type_lock})
	# bush_particle_detect.gd: leaves and a rustle for whoever walks in
	if n.filename.get_file() == "bush.tscn":
		marks.append({"node": n, "type": "bush"})
	if file == "multimesh_remover.gd":
		removers.append([n, n.radius])  # not placed yet: its position is read later
	# fence.gd: the post that closes a run
	if file == "fence.gd":
		n.get_node("Icosphere2").visible = n.show_cap
	if file == "help_sign.gd":
		marks.append({"node": n, "type": "sign", "text": n.text.replace("\n", "|")})
	# anyone or anything that opens a shop
	var scene = n.filename.get_file().get_basename()
	# mushroom_bounce.gd: its area throws the player into the air
	if scene == "mushroom_bounce":
		marks.append({"node": n.get_node("Area"), "type": "bounce"})
		n.get_node("mushroom_1").visible = false
	if n.filename.get_file() == "chalk_canvas.tscn":
		# the script cannot load here, so read what the scene sets on it
		var size = 9.0
		var state = load(n.owner.filename).get_state()
		for i in state.get_node_count():
			if state.get_node_name(i) != n.name: continue
			for p in state.get_node_property_count(i):
				if state.get_node_property_name(i, p) == "canvas_size": size = state.get_node_property_value(i, p)
		chalks += 1
		marks.append({"node": n, "type": "chalk", "size": size, "id": chalks})
	if scene == "waterfall_particle":
		marks.append({"node": n, "type": "fall"})
	if n is AudioStreamPlayer3D and n.stream and n.stream.resource_path.ends_with("waterfall.ogg"):
		marks.append({"node": n, "type": "roar"})
	if SHOPS.has(scene):
		marks.append({"node": n, "type": "npc", "id": SHOPS[scene]})
	# the parts that move are drawn by the game
	var moving = {"npc_general": "body_anchor", "npc_boat": "dock_house", "npc_main": "root"}
	if moving.has(scene):
		var part = n.get_node(moving[scene])
		marks.append({"node": part, "type": "part", "id": scene})
		if scene == "npc_boat":
			part.get_node("MeshInstance").visible = false
			part.get_node("AnimatedSprite3D").visible = false
		else:
			part.visible = false
	for c in n.get_children(): collect(c)

func triangles(shape_node):
	var shape = shape_node.shape
	var xf = shape_node.global_transform
	var out = []
	if shape is ConcavePolygonShape:
		for v in shape.get_faces(): out.append(xf.xform(v))
	elif shape is BoxShape:
		var e = shape.extents
		var c = []
		for i in 8: c.append(xf.xform(Vector3(e.x if i & 1 else -e.x, e.y if i & 2 else -e.y, e.z if i & 4 else -e.z)))
		for q in [[0, 1, 3, 2], [4, 6, 7, 5], [0, 4, 5, 1], [2, 3, 7, 6], [0, 2, 6, 4], [1, 5, 7, 3]]:
			for i in [0, 1, 2, 0, 2, 3]: out.append(c[q[i]])
	elif shape is CylinderShape or shape is CapsuleShape:
		# a twelve-sided prism, its ends closed
		var r = shape.radius
		var h = shape.height * 0.5 + (r if shape is CapsuleShape else 0.0)
		var up = Basis(Vector3(1, 0, 0), PI / 2) if shape is CapsuleShape else Basis()
		for i in 12:
			var a = TAU * i / 12.0
			var b = TAU * (i + 1) / 12.0
			var p = Vector3(cos(a) * r, 0, sin(a) * r)
			var q = Vector3(cos(b) * r, 0, sin(b) * r)
			var y = Vector3(0, h, 0)
			for v in [p - y, q - y, q + y, p - y, q + y, p + y, y, p + y, q + y, -y, q - y, p - y]:
				out.append(xf.xform(up.xform(v)))
	elif shape is SphereShape or shape is ConvexPolygonShape:
		var faces = shape.get_debug_mesh() if shape.has_method("get_debug_mesh") else null
		if faces != null: print("SHAPE debug only ", shape.get_class())
		else: print("SHAPE not exported ", shape.get_class(), " ", shape_node.get_path())
	elif shape != null:
		print("SHAPE not exported ", shape.get_class(), " ", shape_node.get_path())
	return out

func write_tris(f, tag, tris):
	var i = 0
	while i + 2 < tris.size():
		var line = tag
		for k in 3:
			var v = tris[i + k]
			line += " %.3f %.3f %.3f" % [v.x, v.y, v.z]
		f.store_line(line)
		i += 3

func shapes_under(n, out):
	if n is CollisionShape and not n.disabled: out.append_array(triangles(n))
	for c in n.get_children(): shapes_under(c, out)

# what the camera's spring arm (mask 256) stops at
func camera_solids(n, f):
	if n is StaticBody:
		if n.collision_layer & 256 != 0:
			var tris = []
			shapes_under(n, tris)
			write_tris(f, "cam", tris)
			# where a cast's ray can land the bobber
			if n.is_in_group("valid_water"): write_tris(f, "bob", tris)
		return
	for c in n.get_children(): camera_solids(c, f)

func solids(n, f):
	if n is StaticBody:
		# only what the player collides with (its collision_mask)
		if n.collision_layer & 268435459 == 0: return
		var tris = []
		shapes_under(n, tris)
		write_tris(f, "solid", tris)
		return
	if n is Area and n.is_in_group("water"):
		# one box per shape
		for c in n.get_children():
			if not (c is CollisionShape) or c.disabled: continue
			var tris = triangles(c)
			if tris.empty(): continue
			var lo = tris[0]
			var hi = tris[0]
			for v in tris:
				lo = Vector3(min(lo.x, v.x), min(lo.y, v.y), min(lo.z, v.z))
				hi = Vector3(max(hi.x, v.x), max(hi.y, v.y), max(hi.z, v.z))
			f.store_line("water %s %s" % [v3(lo), v3(hi)])
		return
	for c in n.get_children(): solids(c, f)

func v3(v): return "%.3f %.3f %.3f" % [v.x, v.y, v.z]

# what a step sounds like where it lands, by the material of what is drawn there
func ground_type(m, n):
	if m == null: return ""
	var file = m.resource_path.get_file()
	var tex = ""
	if m is SpatialMaterial and m.albedo_texture: tex = m.albedo_texture.resource_path.get_file()
	if "path" in n.name.to_lower() or "path" in n.get_parent().name.to_lower(): return "gravel"
	if file in ["wood.tres", "brown.tres", "dark_brown.tres", "dark_brown_alt.tres", "tan.tres", "very_dark_brown.tres"]: return "wood"
	if file.begins_with("gray") or file == "concrete.tres" or tex == "sand2.png": return "stone"
	if tex == "sand.png" or file == "sand.tres": return "sand"
	return ""

func grounds(n, f):
	if n is MeshInstance and n.mesh and n.visible:
		var xf = n.global_transform
		for s in n.mesh.get_surface_count():
			var m = n.get_surface_material(s)
			if m == null: m = n.material_override
			if m == null: m = n.mesh.surface_get_material(s)
			var type = ground_type(m, n)
			if type == "": continue
			var a = n.mesh.surface_get_arrays(s)
			var v = a[Mesh.ARRAY_VERTEX]
			var idx = a[Mesh.ARRAY_INDEX]
			if idx == null or idx.size() == 0: idx = range(v.size())
			var tris = []
			var i = 0
			while i + 2 < idx.size():
				var x = xf.xform(v[idx[i]]); var y = xf.xform(v[idx[i + 1]]); var z = xf.xform(v[idx[i + 2]])
				var c = (y - x).cross(z - x)
				if c.length() > 0.0001 and abs(c.y) / c.length() > 0.7: tris.append_array([x, y, z])
				i += 3
			write_tris(f, "ground " + type, tris)
	for c in n.get_children(): grounds(c, f)

func export_zone(zone, map):
	var dir = out_dir + "/zones/" + zone.name
	reset()
	Directory.new().make_dir_recursive(dir)
	var keep_out = out_dir
	out_dir = dir
	walk(zone)
	save_pack(dir)
	out_dir = keep_out
	var f = File.new()
	f.open(dir + "/zone.txt", File.WRITE)
	solids(zone, f)
	grounds(zone, f)
	camera_solids(zone, f)
	for m in marks:
		if not zone.is_a_parent_of(m.node): continue
		var at = v3(m.node.global_transform.origin)
		if m.type == "spawn": f.store_line("spawn %s %s" % [m.id, at])
		elif m.type == "bush": f.store_line("bush %s %f" % [at, m.node.global_transform.basis.get_scale().x])
		elif m.type == "fall":
			var t = m.node.global_transform
			f.store_line("fall %s %s %s" % [at, v3(t.basis.x), v3(t.basis.z)])
		elif m.type == "chalk": f.store_line("chalk %d %s %f" % [m.id, at, m.size])
		elif m.type == "roar": f.store_line("roar %s" % at)
		elif m.type == "npc":
			f.store_line("npc %s %s" % [m.id, at])
			# npc_test.gd cam_offset, and the creature that pops out of the dirt
			var cam = "Position3D2" if m.node.has_node("Position3D2") else "Position3D"
			if m.node.has_node(cam):
				var c = m.node.get_node(cam).global_transform
				f.store_line("npccam %s %s" % [v3(c.origin), v3(-c.basis.z.normalized())])
			if m.node.has_node("npc_baitsell/Spatial"):
				var d = m.node.get_node("npc_baitsell/Spatial").global_transform
				f.store_line("depot %s %s %s %s" % [v3(d.basis.x), v3(d.basis.y), v3(d.basis.z), v3(d.origin)])
		elif m.type == "part":
			var t = m.node.global_transform
			f.store_line("part %s %s %s %s %s" % [m.id, v3(t.basis.x), v3(t.basis.y), v3(t.basis.z), v3(t.origin)])
			if m.id == "npc_general":
				var h = m.node.global_transform.affine_inverse() * m.node.get_node("possum_shoppum/head_anchor").global_transform
				var s = h.basis.get_scale()
				f.store_line("head %s %s" % [v3(h.origin), v3(s)])
		elif m.type == "sign": f.store_line("sign %s %s" % [at, m.text])
		elif m.type == "popup":
			var t = m.node.global_transform
			var k = t.basis.get_scale().x
			f.store_line("popup %s %f" % [v3(t.origin + Vector3(0, m.height * m.size * k, 0)), m.size * k])
		elif m.type == "bounce":
			var box = []
			shapes_under(m.node, box)
			if box.empty(): continue
			var low = box[0]
			var high = box[0]
			for v in box:
				low = Vector3(min(low.x, v.x), min(low.y, v.y), min(low.z, v.z))
				high = Vector3(max(high.x, v.x), max(high.y, v.y), max(high.z, v.z))
			f.store_line("bounce %s %s" % [v3(low), v3(high)])
			# the cap is drawn by the game, which squashes it
			var t = m.node.get_parent().global_transform
			f.store_line("part mushroom_bounce %s %s %s %s" % [v3(t.basis.x), v3(t.basis.y), v3(t.basis.z), v3(t.origin)])
		elif m.type == "exit" or m.type == "fish":
			var tris = []
			shapes_under(m.node, tris)
			if tris.empty(): continue
			var lo = tris[0]
			var hi = tris[0]
			for v in tris:
				lo = Vector3(min(lo.x, v.x), min(lo.y, v.y), min(lo.z, v.z))
				hi = Vector3(max(hi.x, v.x), max(hi.y, v.y), max(hi.z, v.z))
			if m.type == "fish": f.store_line("fish %s %s %s %f %f %f %s %f %d" % [v3(lo), v3(hi), m.fish if m.fish != "" else "ocean", m.boost, m.junk, m.quality, m.alt if m.alt != "" else "-", m.alt_chance, int(m.lock)])
			else: f.store_line("exit %s %s %s %s %d %s" % [v3(lo), v3(hi), m.zone, m.spawn, m.cash, m.text])
	# where world.gd puts its fish spots and portals
	if zone.has_node("tank_insert/CollisionShape"):
		f.store_line("point tank " + v3(zone.get_node("tank_insert/CollisionShape").global_transform.origin))
	for group in ["fish_spawn", "hidden_spot", "aqua_spawn_loc", "trash_point", "shoreline_point"]:
		for point in get_nodes_in_group(group):
			if zone.is_a_parent_of(point): f.store_line("point %s %s" % [group, v3(point.global_transform.origin)])
	if zone.name == "tutorial_zone": f.store_line("spawn start " + v3(map.get_node("tutorial_spawn_position").global_transform.origin))
	if zone.name == "main_zone": f.store_line("spawn start " + v3(map.get_node("spawn_position").global_transform.origin))
	f.close()
	print("ZONE ", zone.name, " surfaces=", surfaces.size(), " instances=", instances.size())

var frame = 0
var map

func _init():
	seed(1)
	Engine.time_scale = 0.0
	out_dir = OS.get_environment("OUT")
	map = load("res://Scenes/Map/main_map.tscn").instance()
	collect(map)
	strip(map)
	env = map.get_node("WorldEnvironment").environment
	sky_light = map.get_node("WorldEnvironment/DirectionalLight")
	get_root().add_child(map)

# what placed props stop, hold and fish like, about their own origin
func prop_shapes(n, code, f):
	if n is StaticBody:
		var tris = []
		shapes_under(n, tris)
		if n.collision_layer & 268435459 != 0: write_tris(f, "%s solid" % code, tris)
		if n.is_in_group("valid_water"): write_tris(f, "%s bob" % code, tris)
		return
	if n is Area and (n.is_in_group("water") or n.has_meta("fish")):
		var tris = []
		shapes_under(n, tris)
		if tris.empty(): return
		var lo = tris[0]
		var hi = tris[0]
		for v in tris:
			lo = Vector3(min(lo.x, v.x), min(lo.y, v.y), min(lo.z, v.z))
			hi = Vector3(max(hi.x, v.x), max(hi.y, v.y), max(hi.z, v.z))
		if n.is_in_group("water"): f.store_line("%s water %s %s" % [code, v3(lo), v3(hi)])
		else: f.store_line("%s fish %s %s" % [code, v3(lo), v3(hi)])
		return
	for c in n.get_children(): prop_shapes(c, code, f)

func mark_fishing(n):
	var s = n.get_script()
	if s and s.resource_path.get_file() == "fish_zone.gd": n.set_meta("fish", true)
	for c in n.get_children(): mark_fishing(c)

func export_props():
	var f = File.new()
	f.open(out_dir + "/zones/props.txt", File.WRITE)
	for p in ["chair", "greenscreen", "rock", "table", "therapist_chair", "toilet", "well"]:
		var scene = load("res://Scenes/Entities/Props/prop_%s.tscn" % p).instance()
		mark_fishing(scene)
		strip(scene)
		get_root().add_child(scene)
		prop_shapes(scene, p, f)
		scene.queue_free()
	f.close()

func _idle(delta):
	frame += 1
	if frame != 5: return false
	lights = [sky_light]
	print("ZONES ", map.get_node("zones").get_children())
	for zone in map.get_node("zones").get_children():
		zone.visible = true
		export_zone(zone, map)
	export_props()
	quit()
	return true
