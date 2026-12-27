# dumps the cat: skeleton, animatons, cosmetics, rod, bobbers, line
# run it like godot_export.gd, on a copy without autoloads:
#   OUT=<out> godot3 --path <copy> -s tool/godot_export_character.gd
# then copy <out> to .chicago_export/character/
extends SceneTree

const ANIMS = ["idle", "walking", "run", "sneaking", "diving", "sit002", "arms_moving", "thinking",
	"talking", "arms_holding_tool", "arms_holding_item", "rod_wind", "rod_cast", "rod_idle", "rod_reel",
	"rod_retract", "rod_struggle", "equip", "drink", "drown",
	"-loop arms_holding_drink", "-loop arms_holding_guitar",
	"emote_wave", "emote_love", "emote_angry", "emote_sad", "emote_surprised", "emote_cheer", "emote_bark"]

var out_dir
var f
var textures = []
var tex_ids = {}
var materials = []
var mat_ids = {}
var meshes = []
var mesh_ids = {}
var skel

func texture_id(t):
	if t == null: return -1
	var key = t.resource_path if t.resource_path != "" else str(t.get_instance_id())
	if not tex_ids.has(key):
		var img = t.get_data()
		if img.is_compressed(): img.decompress()
		if img.has_mipmaps(): img.clear_mipmaps()
		img.save_png(out_dir + "/t%d.png" % textures.size())
		tex_ids[key] = textures.size()
		textures.append([t.flags, img.get_width(), img.get_height()])
	return tex_ids[key]

# a plain or textured surface
func material_id(m, fallback = Color(1, 1, 1, 1)):
	var color = fallback
	var tex = -1
	var cull = true
	var unshaded = false
	if m is SpatialMaterial:
		color = m.albedo_color
		tex = texture_id(m.albedo_texture)
		cull = m.params_cull_mode == 0
		unshaded = m.flags_unshaded
	elif m is ShaderMaterial:
		for p in ["albedo", "color", "color_a", "albedo_color"]:
			var v = m.get_shader_param(p)
			if v is Color:
				color = v
				break
		var t = m.get_shader_param("texture_albedo")
		if t == null: t = m.get_shader_param("albedo")
		if t is Texture: tex = texture_id(t)
		# a flag: the game waves it
		if m.shader and "uv_offset_texture" in m.shader.code: unshaded = 2
		if m.shader and "wobble_amount" in m.shader.code: unshaded = true
		# the water of a well or a toilet: the game gives it the sea's
		if m.shader and "gersner_wave" in m.shader.code: unshaded = 3
	return add_material(color, tex, cull, unshaded)

func add_material(color, tex, cull, unshaded):
	var key = str(color) + str(tex) + str(cull) + str(unshaded)
	if not mat_ids.has(key):
		mat_ids[key] = materials.size()
		materials.append([color, tex, cull, unshaded])
	return mat_ids[key]

func xform(t):
	for v in [t.basis.x, t.basis.y, t.basis.z, t.origin]:
		f.store_float(v.x); f.store_float(v.y); f.store_float(v.z)

# a mesh as {bone, offset, binds, surfaces}: skinned
func add_mesh(mesh, skin, surface_materials, bone = -1, offset = Transform()):
	var binds = []
	var surfaces = []
	for s in mesh.get_surface_count():
		var a = mesh.surface_get_arrays(s)
		var mat = surface_materials[min(s, surface_materials.size() - 1)]
		if mat == -2: mat = material_id(mesh.surface_get_material(s))
		var skinned = bone == -1 and a[Mesh.ARRAY_BONES] != null and a[Mesh.ARRAY_BONES].size() > 0
		surfaces.append([mat, a, skinned])
		if skinned and binds.empty():
			if skin != null:
				for i in skin.get_bind_count():
					var b = skin.get_bind_bone(i)
					if b < 0: b = skel.find_bone(skin.get_bind_name(i))
					binds.append([max(b, 0), skin.get_bind_pose(i)])
			else:
				for b in skel.get_bone_count():
					binds.append([b, global_rest(skel, b).affine_inverse()])
	meshes.append({"bone": bone, "offset": offset, "binds": binds, "surfaces": surfaces})
	return meshes.size() - 1

func global_rest(s, b):
	var t = s.get_bone_rest(b)
	var p = s.get_bone_parent(b)
	while p >= 0:
		t = s.get_bone_rest(p) * t
		p = s.get_bone_parent(p)
	return t

func store_mesh(m):
	f.store_32(m.bone)
	xform(m.offset)
	f.store_32(m.binds.size())
	for b in m.binds:
		f.store_32(b[0])
		xform(b[1])
	f.store_32(m.surfaces.size())
	for surface in m.surfaces:
		var a = surface[1]
		var pos = a[Mesh.ARRAY_VERTEX]
		var nrm = a[Mesh.ARRAY_NORMAL]
		var uv = a[Mesh.ARRAY_TEX_UV]
		f.store_32(surface[0])
		f.store_32(int(surface[2]))
		f.store_32(pos.size())
		for i in pos.size():
			f.store_float(pos[i].x); f.store_float(pos[i].y); f.store_float(pos[i].z)
			f.store_float(nrm[i].x); f.store_float(nrm[i].y); f.store_float(nrm[i].z)
			var t = uv[i] if uv != null and uv.size() > i else Vector2()
			f.store_float(t.x); f.store_float(t.y)
		if surface[2]:
			var bones = a[Mesh.ARRAY_BONES]
			var weights = a[Mesh.ARRAY_WEIGHTS]
			for i in pos.size() * 4: f.store_32(int(bones[i]))
			for i in pos.size() * 4: f.store_float(weights[i])
		var index = a[Mesh.ARRAY_INDEX]
		if index == null:
			index = PoolIntArray()
			for i in pos.size(): index.append(i)
		f.store_32(index.size())
		# a mirrored model: turn its triangles round, as Godot turns the culling
		var turned = m.bone == -2 and m.offset.basis.determinant() < 0
		for i in index.size(): f.store_32(index[i - i % 3 + [0, 2, 1][i % 3]] if turned else index[i])

func files(path, list):
	var dir = Directory.new()
	dir.open(path)
	dir.list_dir_begin(true, true)
	var name = dir.get_next()
	while name != "":
		if dir.current_is_dir(): files(path + "/" + name, list)
		elif name.ends_with(".tres"): list.append(path + "/" + name)
		name = dir.get_next()

var frame = 0

# world.gd: prop_code and scene
const PROPS = {"picnic": "prop_picnic", "canvas": "prop_canvas", "bush": "prop_bush", "rock": "prop_rock",
	"fish_trap": "prop_fish_trap", "fish_trap_ocean": "prop_fish_trap_ocean",
	"island_tiny": "prop_island_tiny_spawn", "island_med": "prop_island_med_spawn",
	"island_big": "prop_island_big_spawn", "boombox": "prop_boombox", "well": "prop_well",
	"campfire": "prop_campfire", "chair": "prop_chair", "table": "prop_table",
	"therapist_chair": "prop_therapist_chair", "toilet": "prop_toilet", "whoopie": "prop_whoopie",
	"beer": "prop_beer", "greenscreen": "prop_greenscreen", "portable_bait": "prop_portable_bait"}

func prop_meshes(n, to_root, out, sprites = false):
	if n is Spatial and not n.visible: return
	if sprites and n is Sprite3D and n.texture != null:
		var quad = QuadMesh.new()
		quad.size = n.texture.get_size() * n.pixel_size
		var face = SpatialMaterial.new()
		face.albedo_texture = n.texture
		face.params_cull_mode = 2
		var placed = to_root * n.global_transform
		if n.flip_h: placed = placed * Transform().scaled(Vector3(-1, 1, 1))
		out.append(add_mesh(quad, null, [material_id(face)], -2, placed))
	if n is MeshInstance and n.mesh != null:
		var mats = []
		for s in n.mesh.get_surface_count():
			var m = n.material_override
			if m == null: m = n.get_surface_material(s)
			if m == null: m = n.mesh.surface_get_material(s)
			mats.append(material_id(m))
		out.append(add_mesh(n.mesh, null, mats, -2, to_root * n.global_transform))
	if sprites and n is AnimatedSprite3D and n.frames != null:
		var t = n.frames.get_frame(n.animation, n.frame)
		var quad = QuadMesh.new()
		quad.size = t.get_size() * n.pixel_size
		var face = SpatialMaterial.new()
		face.albedo_texture = t
		face.params_cull_mode = 2
		var at = to_root * n.global_transform
		if n.flip_h: at = at * Transform().scaled(Vector3(-1, 1, 1))
		out.append(add_mesh(quad, null, [material_id(face)], -2, at))
	for c in n.get_children(): prop_meshes(c, to_root, out, sprites)

# a rod's skin in its three bends, and where the line leaves it in each
func bake_rod(rod):
	var rs = rod.get_node("fishing_rod_main/Armature/Skeleton")
	var cylinder = rs.get_node("Cylinder")
	var rp = rod.get_node("fishing_rod_main/AnimationPlayer")
	var rod_mats = []
	for i in cylinder.mesh.get_surface_count():
		var m = cylinder.material_override
		if m == null: m = cylinder.get_surface_material(i)
		if m == null: m = cylinder.mesh.surface_get_material(i)
		rod_mats.append(material_id(m))
	var rod_poses = []
	var tips = []
	for pose in ["revcastbend001", "ref", "castbend"]:
		for b in rs.get_bone_count(): rs.set_bone_pose(b, Transform())
		rp.play(pose)
		rp.seek(rp.get_animation(pose).length, true)
		var space = rod.global_transform.affine_inverse() * rs.global_transform
		var made = []
		var binds = []
		for i in cylinder.skin.get_bind_count():
			var b = cylinder.skin.get_bind_bone(i)
			if b < 0: b = rs.find_bone(cylinder.skin.get_bind_name(i))
			binds.append(space * rs.get_bone_global_pose(b) * cylinder.skin.get_bind_pose(i))
		for s in cylinder.mesh.get_surface_count():
			var a = cylinder.mesh.surface_get_arrays(s)
			var p = PoolVector3Array()
			var n = PoolVector3Array()
			for v in a[Mesh.ARRAY_VERTEX].size():
				var at = Vector3()
				var dir = Vector3()
				for k in 4:
					var w = a[Mesh.ARRAY_WEIGHTS][v * 4 + k]
					if w <= 0.0: continue
					var x = binds[int(a[Mesh.ARRAY_BONES][v * 4 + k])]
					at += x.xform(a[Mesh.ARRAY_VERTEX][v]) * w
					dir += x.basis.xform(a[Mesh.ARRAY_NORMAL][v]) * w
				p.append(at)
				n.append(dir.normalized())
			a[Mesh.ARRAY_VERTEX] = p
			a[Mesh.ARRAY_NORMAL] = n
			a[Mesh.ARRAY_BONES] = null
			made.append([rod_mats[s], a, false])
		meshes.append({"bone": -1, "offset": Transform(), "binds": [], "surfaces": made})
		rod_poses.append(meshes.size() - 1)
		# the line leaves the rod at its hotspot
		var tip_bone = rs.find_bone("Bone.005")
		var tip = rs.get_node("BoneAttachment/Position3D").transform
		tips.append((space * rs.get_bone_global_pose(tip_bone) * tip).origin)
	return [rod_poses, tips]

func _init():
	out_dir = OS.get_environment("OUT")

func strip(n):
	n.set_script(null)
	for c in n.get_children(): strip(c)

func _idle(_delta):
	frame += 1
	if frame != 3: return false
	export_all()
	quit()
	return true

func export_all():
	var player = load("res://Scenes/Entities/Player/player.tscn").instance()
	strip(player)
	get_root().add_child(player)
	player.get_node("body/AnimationTree").active = false
	skel = player.get_node("body/player_body/Armature/Skeleton")
	var anim = player.get_node("body/player_body/AnimationPlayer")
	var to_player = player.global_transform.affine_inverse() * skel.global_transform

	# --- cosmetics -------------------------------------------------------
	var items = []
	var paths = []
	files("res://Resources", paths)
	paths.sort()
	var plain = add_material(Color(1, 1, 1, 1), -1, true, false)
	var body = skel.get_node("body_main")
	var body_mesh = add_mesh(body.mesh, body.skin, [-1])  # -1: the fur
	var rig = load("res://Assets/Models/Cosmetics/rig_main.tres")
	for path in paths:
		var r = load(path)
		if r == null or r.get("resource_type") != "cosmetic": continue
		var item = {"id": path.get_file().get_basename(), "category": r.category, "color": r.main_color,
			"title": r.title, "meshes": [-1, -1], "pattern": [-1, -1, -1], "icon": -1, "alt": -1,
			"mirror": r.mirror_face, "blink": -1}
		if r.category == "pattern":
			for i in min(3, r.body_pattern.size()): item.pattern[i] = texture_id(r.body_pattern[i])
		elif r.category in ["eye", "nose", "mouth"]:
			item.icon = texture_id(r.icon)
			if r.get("alt_eye"): item.alt = texture_id(r.alt_eye)
			if r.get("alt_blink"): item.blink = texture_id(r.alt_blink)
		elif r.category != "bobber" and r.mesh != null and not r.scene_replace:
			for species in 2:
				var mesh = r.mesh
				if r.species_alt_mesh.size() > species and r.species_alt_mesh[species] != null:
					mesh = r.species_alt_mesh[species]
				if species == 1 and mesh == r.mesh:
					item.meshes[1] = item.meshes[0]
					continue
				var mats = [-1]  # -1: coloured by the fur shader
				if r.category == "tail":
					mats = [-1]
				elif r.material:
					mats = [material_id(r.material)]
					if r.secondary_material: mats.append(material_id(r.secondary_material))
					if r.third_material: mats.append(material_id(r.third_material))
				elif r.category != "species":
					mats = [add_material(r.main_color, -1, true, false)]
				if r.category == "tail":
					# the mesh node in tail_cat.tscn
					item.meshes[species] = add_mesh(mesh, null, mats, -2,
						Transform(Basis(Vector3(10, 0, 0), Vector3(0, 10, 0), Vector3(0, 0, 10)), Vector3(0, -3.85, 1.348)))
				else:
					item.meshes[species] = add_mesh(mesh, r.mesh_skin if r.mesh_skin else rig, mats)
		elif r.category == "bobber" and r.mesh != null:
			var mats = [material_id(r.material)]
			if r.secondary_material: mats.append(material_id(r.secondary_material))
			if r.third_material: mats.append(material_id(r.third_material))
			item.meshes[0] = add_mesh(r.mesh, null, mats, -2, Transform().scaled(Vector3(0.18, 0.18, 0.18)))
		items.append(item)

	# --- face ------------------------------------------------------------
	var face_bone = skel.find_bone("head")
	var face = skel.get_node("face/player_face")
	var faces = []
	for species in ["cat_face", "dog_face"]:
		face.get_node("AnimationPlayer").play(species)
		face.get_node("AnimationPlayer").seek(0.0, true)
		var parts = []
		for part in ["eye_l", "eye_r", "mouth_l", "mouth_r", "nose", "blush"]:
			var s = face.get_node(part)
			parts.append([face.transform * s.transform, s.flip_h, s.offset, s.pixel_size, s.hframes, s.frame])
		faces.append(parts)

	# --- rod, line -------------------------------------------------------
	var rod = load("res://Scenes/ItemMeshes/Rods/basic_fishing_rod.tscn").instance()
	strip(rod)
	rod.get_node("AnimationTree").active = false
	get_root().add_child(rod)
	var basic = bake_rod(rod)
	var rod_poses = basic[0]
	var tips = basic[1]

	# --- everything else held as a model -----------------------------------
	var held = []
	for path in paths:
		var r = load(path)
		if r == null or not r.get("show_scene") or r.get("item_scene") == null: continue
		var scene = r.item_scene.instance()
		strip(scene)
		var tree = scene.get_node_or_null("AnimationTree")
		if tree != null: tree.active = false
		get_root().add_child(scene)
		var id = path.get_file().get_basename()
		if scene.has_node("fishing_rod_main/Armature/Skeleton"):
			var made = bake_rod(scene)
			held.append([id, true, made[0], made[1]])
		else:
			var made = []
			prop_meshes(scene, scene.global_transform.affine_inverse(), made)
			held.append([id, false, made, []])
		scene.queue_free()
	var line = load("res://Assets/Models/rope.obj")
	var line_mesh = add_mesh(line, null, [add_material(Color("ffeed5"), -1, true, false)], -2,
		Transform().scaled(Vector3(0.1, 0.1, 0.1)))

	var props = []
	var codes = PROPS.keys()
	codes.sort()
	for code in codes:
		var scene = load("res://Scenes/Entities/Props/%s.tscn" % PROPS[code]).instance()
		strip(scene)
		get_root().add_child(scene)
		var made = []
		# the campfire's flames wobble on thier own: each a prop of its own
		if code == "campfire":
			for i in 3:
				var flame = scene.get_node("campfire_flame" + ("" if i == 0 else str(i + 1)))
				var alone = []
				prop_meshes(flame, flame.global_transform.affine_inverse(), alone)
				props.append(["flame%d" % i, alone])
				flame.visible = false
		# a fishing buddy's eyes blink, so they are a prop of their own
		if code.begins_with("fish_trap"):
			var eyes = scene.get_node("Interactable/idle_fish/main/eyes")
			var alone = []
			prop_meshes(eyes, scene.global_transform.affine_inverse(), alone)
			props.append([code + "_eyes", alone])
			eyes.visible = false
		prop_meshes(scene, scene.global_transform.affine_inverse(), made)
		props.append([code, made])
		scene.queue_free()
	# the shopkeepers of the sell spots, meshes in the cube's own space
	for depot in [["depot_sell", "npc_sell"], ["depot_sell_alt", "npc_sell_small"],
			["spectral_hand", "../Spectral/spectral_shop"]]:
		var scene = load("res://Scenes/Interactables/NPCs/%s.tscn" % depot[1]).instance()
		strip(scene)
		get_root().add_child(scene)
		var cube = scene.get_node("npc_baitsell/Spatial/Cube")
		var made = []
		prop_meshes(cube, cube.global_transform.affine_inverse(), made, true)
		props.append([depot[0], made])
		scene.queue_free()
	# the shopkeepers that move while you watch, in parts
	var possum = load("res://Scenes/Interactables/NPCs/npc_general.tscn").instance()
	strip(possum)
	get_root().add_child(possum)
	var anchor = possum.get_node("body_anchor")
	var head = anchor.get_node("possum_shoppum/head_anchor")
	head.visible = false
	var torso = []
	prop_meshes(anchor, anchor.global_transform.affine_inverse(), torso, true)
	props.append(["npc_possum", torso])
	head.visible = true
	head.rotation = Vector3()
	for shut in [false, true]:
		for eye in [["eye", not shut], ["eye2", not shut], ["eyeb3", shut], ["eyeb4", shut]]:
			head.get_node("head/Spatial/" + eye[0]).visible = eye[1]
		var made = []
		prop_meshes(head, head.global_transform.affine_inverse(), made, true)
		props.append(["npc_possum_blink" if shut else "npc_possum_head", made])
	possum.queue_free()
	var boat = load("res://Scenes/Interactables/NPCs/npc_boat.tscn").instance()
	strip(boat)
	get_root().add_child(boat)
	var house = boat.get_node("dock_house")
	for part in [["npc_boat_shutter", "MeshInstance", 0], ["npc_boat_face", "AnimatedSprite3D", 0],
			["npc_boat_blink", "AnimatedSprite3D", 1]]:
		var node = house.get_node(part[1])
		if node is AnimatedSprite3D:
			node.frame = int(min(part[2], node.frames.get_frame_count(node.animation) - 1))
		var made = []
		prop_meshes(node, house.global_transform.affine_inverse(), made, true)
		props.append([part[0], made])
	boat.queue_free()
	var frog = load("res://Scenes/Interactables/NPCs/npc_main.tscn").instance()
	strip(frog)
	get_root().add_child(frog)
	var stand = frog.get_node("root")
	var parts = []
	prop_meshes(stand, stand.global_transform.affine_inverse(), parts, true)
	props.append(["npc_frog", parts])
	frog.queue_free()
	var cap = load("res://Scenes/Map/Props/mushroom_bounce.tscn").instance()
	strip(cap)
	get_root().add_child(cap)
	var round_cap = []
	prop_meshes(cap.get_node("mushroom_1"), cap.global_transform.affine_inverse(), round_cap)
	props.append(["mushroom_bounce", round_cap])
	cap.queue_free()
	# what the metal detector digs up
	var buried = load("res://Scenes/Entities/MetalSpawn/metal_spawn.tscn").instance()
	strip(buried)
	get_root().add_child(buried)
	var mound = []
	var heap = buried.get_node("Icosphere2")
	heap.visible = true
	prop_meshes(heap, buried.global_transform.affine_inverse(), mound)
	props.append(["metal_mound", mound])
	buried.queue_free()
	# what world.gd spawns: a fish spot's fins, the meteor and a rain cloud
	for special in [["event_fish", "FishSpawn/fish_spawn", "pivot/body"], ["event_meteor", "MeteorSpawn/meteor_spawn", "meatyore"],
			["event_cloud", "RainCloud/raincloud", "mesh"]]:
		var scene = load("res://Scenes/Entities/%s.tscn" % special[1]).instance()
		strip(scene)
		get_root().add_child(scene)
		var part = scene.get_node(special[2])
		if special[0] == "event_meteor":
			# hidden and out of the way until it has landed
			part.visible = true
			# its pose at rest (the "main" animation's last keys)
			part.translation = Vector3()
			part.rotation = Vector3()
			part.scale = Vector3(1, 1, 1)
		var made = []
		prop_meshes(part, scene.global_transform.affine_inverse(), made)
		props.append([special[0], made])
		scene.queue_free()

	# --- write -----------------------------------------------------------
	f = File.new()
	f.open(out_dir + "/character.bin", File.WRITE)
	f.store_32(0x31524843)
	f.store_32(textures.size())
	for t in textures:
		f.store_32(t[0]); f.store_32(t[1]); f.store_32(t[2])
	f.store_32(materials.size())
	for m in materials:
		for c in [m[0].r, m[0].g, m[0].b, m[0].a]: f.store_float(c)
		f.store_32(m[1])
		f.store_32(int(m[2]))
		f.store_32(int(m[3]))
	f.store_32(skel.get_bone_count())
	for b in skel.get_bone_count():
		f.store_pascal_string(skel.get_bone_name(b))
		f.store_32(skel.get_bone_parent(b))
		xform(skel.get_bone_rest(b))
	xform(to_player)

	var names = []
	for name in ANIMS:
		if anim.has_animation(name): names.append(name)
		else: print("NOANIM ", name)
	f.store_32(names.size())
	for name in names:
		var a = anim.get_animation(name)
		var tracks = []
		for t in a.get_track_count():
			if a.track_get_type(t) != Animation.TYPE_TRANSFORM: continue
			var path = str(a.track_get_path(t))
			var bone = skel.find_bone(path.get_slice(":", 1))
			if path.begins_with("Armature/Skeleton:") and bone >= 0: tracks.append([bone, t])
		f.store_pascal_string(name)
		f.store_float(a.length)
		# auto_loop.gd: everything but the wind-up loops
		f.store_32(int(name != "rod_wind"))
		f.store_32(tracks.size())
		for track in tracks:
			f.store_32(track[0])
			var keys = a.track_get_key_count(track[1])
			f.store_32(keys)
			for k in keys:
				var v = a.track_get_key_value(track[1], k)
				f.store_float(a.track_get_key_time(track[1], k))
				for x in [v.location.x, v.location.y, v.location.z, v.rotation.x, v.rotation.y, v.rotation.z,
						v.rotation.w, v.scale.x, v.scale.y, v.scale.z]:
					f.store_float(x)

	f.store_32(meshes.size())
	for m in meshes: store_mesh(m)
	f.store_32(body_mesh)
	f.store_32(line_mesh)
	for i in 3: f.store_32(rod_poses[i])
	for t in tips:
		f.store_float(t.x); f.store_float(t.y); f.store_float(t.z)

	# where things hang: the hand (item.r), the head and the tail
	f.store_32(skel.find_bone("item.r"))
	f.store_32(face_bone)
	f.store_32(skel.find_bone("pelvis"))
	xform(skel.get_node("tail/holder").transform)
	var rot_point = load("res://Scenes/Entities/Player/Tails/tail_cat.tscn").instance().get_node("rot_point")
	xform(rot_point.transform)
	for species in faces:
		for p in species:
			xform(p[0])
			f.store_32(int(p[1]))
			f.store_float(p[2].x); f.store_float(p[2].y); f.store_float(p[3])
			f.store_32(p[4])
			f.store_32(p[5])

	f.store_32(items.size())
	for item in items:
		f.store_pascal_string(item.id)
		f.store_pascal_string(item.category)
		f.store_pascal_string(item.title)
		for c in [item.color.r, item.color.g, item.color.b]: f.store_float(c)
		for v in item.meshes + item.pattern + [item.icon, item.alt, item.blink, int(item.mirror)]:
			f.store_32(v)
	f.store_32(props.size())
	for prop in props:
		f.store_pascal_string(prop[0])
		f.store_32(prop[1].size())
		for m in prop[1]: f.store_32(m)
	f.store_32(held.size())
	for h in held:
		f.store_pascal_string(h[0])
		f.store_32(int(h[1]))
		f.store_32(h[2].size())
		for m in h[2]: f.store_32(m)
		for t in h[3]:
			f.store_float(t.x); f.store_float(t.y); f.store_float(t.z)
	f.close()
	print("CHARACTER meshes=", meshes.size(), " materials=", materials.size(), " textures=", textures.size(),
		" items=", items.size(), " bones=", skel.get_bone_count(), " anims=", names.size())
