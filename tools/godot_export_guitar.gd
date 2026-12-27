extends SceneTree
# the guitar screen without its strings and markers, and where its controls are
var frame = 0
var g
var v
func strip(n):
	n.set_script(null)
	for c in n.get_children(): strip(c)
func _init():
	v = Viewport.new()
	v.size = Vector2(1920, 1080)
	v.render_target_update_mode = Viewport.UPDATE_ALWAYS
	v.render_target_v_flip = true
	get_root().add_child(v)
	g = load("res://Scenes/Minigames/Guitar/guitar_minigame.tscn").instance()
	strip(g)
	v.add_child(g)
	var neck = g.get_node("fret_main/neck")
	for fret in 16:
		var hbox = load("res://Scenes/Minigames/Guitar/fret_container.tscn").instance()
		neck.add_child(hbox)
		neck.add_child(load("res://Scenes/Minigames/Guitar/fret_texture.tscn").instance())
		for s in 6:
			var b = load("res://Scenes/Minigames/Guitar/fret_button.tscn").instance()
			strip(b)
			b.get_node("TextureRect").visible = false
			hbox.add_child(b)
	var i = 0
	for c in g.find_node("shapes", true, false).get_children():
		i += 1
		c.text = str(i)
func dump(n, path):
	if n is CanvasItem and not n.visible: return
	if n is Control:
		var r = n.get_global_rect()
		var kind = n.get_class()
		if n is Button or path.find("strings_main") >= 0 or path.find("bg") >= 0:
			print("R ", path, " ", kind, " ", int(r.position.x), " ", int(r.position.y), " ", int(r.size.x), " ", int(r.size.y), " ", n.text if n is Button else "")
	for c in n.get_children(): dump(c, path + "/" + c.name)
func _idle(_d):
	frame += 1
	if frame == 2:
		var a = g.get_node_or_null("AnimationPlayer")
		if a != null: a.stop()
		g.get_node("fret_main").rect_position = Vector2()
		g.get_node("ColorRect").rect_position = Vector2()
	if frame == 8:
		dump(g, "")
		var strings = g.get_node("strings_main") if g.has_node("strings_main") else null
		if strings != null: strings.get_node("strings").visible = false
		VisualServer.set_default_clear_color(Color(0, 0, 0))
	# once over black and once over white: the difference is the alpha
	if frame == 14:
		var img = v.get_texture().get_data()
		img.save_png(OS.get_environment("OUT") + "/guitar_black.png")
		VisualServer.set_default_clear_color(Color(1, 1, 1))
	if frame == 20:
		var img = v.get_texture().get_data()
		img.save_png(OS.get_environment("OUT") + "/guitar_white.png")
		quit()
		return true
	return false
