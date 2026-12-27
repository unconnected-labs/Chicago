# dumps the title screen world + saves refrence screenshots
# run with godot 3.5.2 on a COPY of the game, take the [autoload] part out of
# project.godot, and in water_main.gd swap the OptionsMenu / PlayerData stuff for
# the default (high quality):
#   mkdir -p <out>/export <out>/ref
#   OUT=<out>/export godot3 --path <copy> -s tool/godot_export.gd
# then copy <out>/export/{world.bin,*.png} into .chicago_export/
extends SceneTree

const KEEP = ["water_main.gd", "prop_visibility_enabler.gd", "PathFollow.gd"]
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
var frame = 0
var menu
var world

func strip(n):
	var s = n.get_script()
	if s and not (s.resource_path.get_file() in KEEP): n.set_script(null)
	for c in n.get_children(): strip(c)

func _init():
	seed(1)
	Engine.time_scale = 0.0
	out_dir = OS.get_environment("OUT")
	OS.window_size = Vector2(1600, 900)
	set_screen_stretch(SceneTree.STRETCH_MODE_2D, SceneTree.STRETCH_ASPECT_EXPAND, Vector2(1920, 1080))
	menu = load("res://Scenes/Menus/Main Menu/main_menu.tscn").instance()
	strip(menu)
	for n in ["create_lobby_menu", "create_lobby_tag_menu", "lobby_browser"]: menu.get_node(n).hide()
	menu.get_node("HBoxContainer/Label").text = "lamedeveloper v1.12"
	for b in menu.get_node("VBoxContainer").get_children(): b.size_flags_stretch_ratio = 0.5
	world = menu.get_node("world")
	world.get_node("Viewport/main/track_camera/Camera").current = true
	get_root().add_child(menu)

func _idle(delta):
	frame += 1
	if frame == 5:
		world.get_node("Viewport").size = (OS.window_size / 2.25).ceil()
	if frame == 90: shot("full")
	if frame == 92:
		export_all()
		menu.get_node("world").hide()
	if frame == 100:
		shot("gui")
		menu.get_node("world").show()
		for c in menu.get_children():
			if c != world: c.hide()
	if frame == 110:
		shot("world")
		for c in menu.get_children():
			if c != world and not (c.name in ["create_lobby_menu", "create_lobby_tag_menu", "lobby_browser", "save_select"]): c.show()
		dump_gui(menu)
		return true
	return false

func shot(name):
	var img = get_root().get_texture().get_data()
	img.flip_y()
	img.save_png(out_dir + "/../ref/" + name + ".png")

func dump_gui(n):
	if n == world: return
	if n is Control and n.is_visible_in_tree():
		var t = ""
		if "text" in n: t = n.text
		print("GUI ", menu.get_path_to(n), " ", n.get_class(), " ", n.get_global_rect(), " '", t, "'")
	for c in n.get_children(): dump_gui(c)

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
		instances.append([s, material_id(m), xf])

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
			add_mesh(mm.mesh, n.global_transform * mm.get_instance_transform(i), n.material_override, null)
	elif n is GridMap:
		var list = n.get_meshes()
		for i in range(0, list.size(), 2):
			add_mesh(list[i + 1], n.global_transform * list[i], null, null)
	elif n is SpriteBase3D:
		skipped["sprite3d"] = skipped.get("sprite3d", 0) + 1
	elif n is DirectionalLight:
		lights.append(n)
		print("LIGHT ", n.get_path(), " e=", n.light_energy, " neg=", n.light_negative)
	elif n is WorldEnvironment:
		print("ENV ", n.get_path(), " ", n.environment)
	for c in n.get_children(): walk(c)

func export_all():
	var vp = world.get_node("Viewport")
	walk(vp.get_node("main"))
	var cam = vp.get_node("main/track_camera/Camera")
	var env = vp.find_world().environment
	var f = File.new()
	f.open(out_dir + "/world.bin", File.WRITE)
	f.store_32(0x31574843)
	store_xf(f, cam.global_transform)
	f.store_float(cam.fov); f.store_float(cam.near); f.store_float(cam.far)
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
		print("ENVP ", p, " ", v)
	for c in [env.background_color, env.ambient_light_color, env.fog_color, env.fog_sun_color]:
		color(f, c)
		print("ENVC ", c)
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
	print("EXPORT surfaces=", surfaces.size(), " materials=", materials.size(), " instances=", instances.size(), " textures=", textures.size(), " skipped=", skipped)

func store_xf(f, t):
	for v in [t.basis.x, t.basis.y, t.basis.z, t.origin]:
		f.store_float(v.x); f.store_float(v.y); f.store_float(v.z)
