extends SceneTree
# frames of the bag and tackle box behind the menus, from the HUD's own viewports
const COUNTS = {"intro": 33, "zip": 19, "zip_b": 20, "open": 125}
var frame = 0
var jobs = []
var view
var player
var current = -1
func strip(n):
	n.set_script(null)
	for c in n.get_children(): strip(c)
func _init():
	var hud = load("res://Scenes/HUD/playerhud.tscn").instance()
	strip(hud)
	var views = {}
	for name in ["backpack", "tacklebox"]:
		var v = hud.get_node("main/" + name + "/Viewport")
		v.get_parent().remove_child(v)
		v.owner = null
		v.size = Vector2(1280, 720)
		v.render_target_update_mode = Viewport.UPDATE_ALWAYS
		views[name] = v
	# 60 a second of each, at the speed the HUD plays it
	for anim in COUNTS:
		var bag = "tacklebox" if anim == "open" else "backpack"
		for i in COUNTS[anim]: jobs.append([views[bag], bag, anim, i])
	for v in views.values():
		get_root().add_child(v)
		# the viewport reads back without alpha, so key on a flat background
		var env = v.world.environment.duplicate()
		env.background_mode = Environment.BG_COLOR
		env.background_color = Color(1, 0, 1)
		env.background_energy = 1.0
		env.glow_enabled = false
		var world = World.new()
		world.environment = env
		v.world = world
		v.transparent_bg = false
func _idle(_d):
	frame += 1
	if frame % 4 != 1: return false
	if current >= 0:
		var j = jobs[current]
		var img = j[0].get_texture().get_data()
		img.flip_y()
		# the bag never leaves the middle two thirds: bag_art.hpp puts it back
		img = img.get_rect(Rect2(212, 0, 856, 720))
		img.convert(Image.FORMAT_RGBA8)
		img.lock()
		for y in img.get_height():
			for x in img.get_width():
				var c = img.get_pixel(x, y)
				if c.r > 0.98 and c.g < 0.02 and c.b > 0.98: img.set_pixel(x, y, Color(0, 0, 0, 0))
		img.unlock()
		img.save_png(OS.get_environment("OUT") + "/%s_%d.png" % [j[2], j[3]])
	current += 1
	if current == jobs.size():
		quit()
		return true
	var job = jobs[current]
	var p = job[0].get_node("Spatial/" + job[1] + "/AnimationPlayer")
	var last = float(COUNTS[job[2]] - 1)
	p.play(job[2])
	p.seek(p.get_animation(job[2]).length * job[3] / last, true)
	p.stop(false)
	_bake(job[0].get_node("Spatial/" + job[1] + "/Armature/Skeleton"))
	return false

# the viewport never re-skins the mesh here, so pose the vertices by hand
var originals = {}
func _bake(skeleton):
	for mi in skeleton.get_children():
		if not mi is MeshInstance: continue
		if not originals.has(mi): originals[mi] = [mi.mesh, mi.skin]
		var mesh = originals[mi][0]
		var skin = originals[mi][1]
		var binds = []
		for i in skin.get_bind_count():
			var b = skin.get_bind_bone(i)
			if b < 0: b = skeleton.find_bone(skin.get_bind_name(i))
			binds.append(skeleton.get_bone_global_pose(b) * skin.get_bind_pose(i))
		var made = ArrayMesh.new()
		for s in mesh.get_surface_count():
			var a = mesh.surface_get_arrays(s)
			var verts = a[Mesh.ARRAY_VERTEX]
			var normals = a[Mesh.ARRAY_NORMAL]
			var bones = a[Mesh.ARRAY_BONES]
			var weights = a[Mesh.ARRAY_WEIGHTS]
			var per = bones.size() / verts.size()
			for v in verts.size():
				var at = Vector3()
				var n = Vector3()
				for k in per:
					var w = weights[v * per + k]
					if w <= 0.0: continue
					var x = binds[int(bones[v * per + k])]
					at += x.xform(verts[v]) * w
					n += x.basis.xform(normals[v]) * w
				verts.set(v, at)
				normals.set(v, n.normalized())
			a[Mesh.ARRAY_VERTEX] = verts
			a[Mesh.ARRAY_NORMAL] = normals
			a[Mesh.ARRAY_BONES] = null
			a[Mesh.ARRAY_WEIGHTS] = null
			a[Mesh.ARRAY_TANGENT] = null
			made.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a)
			made.surface_set_material(s, mesh.surface_get_material(s))
		mi.skin = null
		mi.skeleton = NodePath("")
		mi.mesh = made
