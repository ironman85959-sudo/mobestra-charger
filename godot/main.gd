extends Node3D

const RX := 90.0
const RZ := 55.0
const HALF := 8.0
const LAPS := 3
var cars: Array = []
var cam: Camera3D
var hud: Label
var touches := {}
var finished := ""
var wait := 3.0

func mat(c: Color, rough := 0.8, metal := 0.0, glow := 0.0) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_color = c
	m.roughness = rough
	m.metallic = metal
	if glow > 0.0:
		m.emission_enabled = true
		m.emission = c
		m.emission_energy_multiplier = glow
	return m

func put(mesh: Mesh, pos: Vector3, m: Material, yaw := 0.0) -> MeshInstance3D:
	var n := MeshInstance3D.new()
	n.mesh = mesh
	n.material_override = m
	n.position = pos
	n.rotation.y = yaw
	add_child(n)
	return n

func box(pos: Vector3, size: Vector3, m: Material, yaw := 0.0) -> void:
	var b := BoxMesh.new()
	b.size = size
	put(b, pos, m, yaw)

func cyl(pos: Vector3, bottom: float, top: float, h: float, m: Material, sides := 16, yaw := 0.0) -> void:
	var c := CylinderMesh.new()
	c.bottom_radius = bottom
	c.top_radius = top
	c.height = h
	c.radial_segments = sides
	put(c, pos, m, yaw)

func point(t: float, off := 0.0) -> Vector3:
	var p := Vector3(RX * cos(t), 0, RZ * sin(t))
	var n := Vector3(cos(t) / RX, 0, sin(t) / RZ).normalized()
	return p + n * off

func ribbon(a: float, b: float, y: float, m: Material) -> void:
	var s := SurfaceTool.new()
	s.begin(Mesh.PRIMITIVE_TRIANGLES)
	s.set_normal(Vector3.UP)
	for i in 160:
		var t0 := TAU * i / 160.0
		var t1 := TAU * (i + 1) / 160.0
		for v in [point(t0, a), point(t0, b), point(t1, a), point(t1, a), point(t0, b), point(t1, b)]:
			s.add_vertex(v + Vector3.UP * y)
	var mm := m.duplicate() as StandardMaterial3D
	mm.cull_mode = BaseMaterial3D.CULL_DISABLED
	put(s.commit(), Vector3.ZERO, mm)

func sky_and_light() -> void:
	var sm := PanoramaSkyMaterial.new()
	sm.panorama = load("res://sunset.hdr")
	var e := Environment.new()
	e.background_mode = Environment.BG_SKY
	e.sky = Sky.new()
	e.sky.sky_material = sm
	e.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	e.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	e.tonemap_exposure = 0.65
	e.background_energy_multiplier = 0.8
	e.glow_enabled = true
	e.glow_intensity = 0.6
	e.fog_enabled = true
	e.fog_light_color = Color("d97b55")
	e.fog_density = 0.0022
	e.fog_sky_affect = 0.0
	var w := WorldEnvironment.new()
	w.environment = e
	add_child(w)
	var sun := DirectionalLight3D.new()
	sun.light_color = Color("ffb070")
	sun.light_energy = 0.9
	sun.rotation_degrees = Vector3(-14, 35, 0)
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 90.0
	add_child(sun)
	var fx = load("res://effects.gd").new()
	fx.setup(e, sun)
	add_child(fx)
	var probe := ReflectionProbe.new()
	probe.size = Vector3(240, 60, 170)
	probe.position.y = 4
	probe.update_mode = ReflectionProbe.UPDATE_ONCE
	add_child(probe)

func scenery() -> void:
	var red := mat(Color("b81f16"), 0.35)
	var dark := mat(Color("191a22"), 0.4)
	var stone := mat(Color("77736c"), 0.9)
	var lamp := mat(Color("ffb347"), 0.5, 0.0, 3.0)
	box(Vector3(0, -1.1, 0), Vector3(600, 2, 600), mat(Color("29452b"), 1.0))
	ribbon(-HALF, HALF, 0.02, mat(Color("24242c"), 0.12, 0.55))
	for side in [-1.0, 1.0]:
		ribbon(side * HALF, side * (HALF + 0.7), 0.05, mat(Color("d8d2c8")))
	for t in [0.0, PI * 0.5, PI]:
		var yaw: float = -atan2(RZ * cos(t), -RX * sin(t)) + PI * 0.5
		var c := point(t)
		var across := Vector3(cos(yaw), 0, -sin(yaw))
		if absf(across.dot(point(t, 1.0) - c)) < 0.7:
			yaw += PI * 0.5
			across = Vector3(cos(yaw), 0, -sin(yaw))
		for s in [-1.0, 1.0]:
			cyl(c + across * s * 9.6 + Vector3.UP * 4.5, 0.6, 0.45, 9, red)
		box(c + Vector3.UP * 7.4, Vector3(21, 0.6, 0.6), red, yaw)
		box(c + Vector3.UP * 9.0, Vector3(23, 0.7, 0.9), red, yaw)
		box(c + Vector3.UP * 9.55, Vector3(25, 0.4, 1.2), dark, yaw)
	var scene := (load("res://diorama.glb") as PackedScene).instantiate() as Node3D
	scene.rotation_degrees.x = -90.0
	scene.scale = Vector3.ONE * 1.1
	scene.position.y = 0.9
	add_child(scene)
	for mi in scene.find_children("*", "MeshInstance3D", true, false):
		var id: String = str(mi.name) + str(mi.get_parent().name)
		if "Sports" in id or "tire" in id or "LED" in id or "Explorer" in id or "Sun at" in id or "Fuji" in id:
			mi.visible = false
	cyl(Vector3(30, 34, -260), 120, 14, 70, mat(Color("3d3a63"), 1.0), 48)
	cyl(Vector3(30, 74.5, -260), 14.2, 4, 11, mat(Color("efe9f2"), 0.8), 48)
	var tree: PackedScene = load("res://sakura.glb")
	for i in 56:
		var t := TAU * i / 56.0 + 0.05
		var n := tree.instantiate() as Node3D
		n.position = point(t, (HALF + 5.0 + (i % 3) * 3.0) * (-1.0 if i % 4 == 0 else 1.0))
		n.rotation.y = i * 1.9
		n.scale = Vector3.ONE * (1.0 + (i % 3) * 0.2)
		add_child(n)
	for i in 36:
		var p := point(TAU * i / 36.0, -(HALF + 1.8))
		box(p + Vector3.UP * 0.7, Vector3(0.35, 1.4, 0.35), stone)
		box(p + Vector3.UP * 1.65, Vector3(0.7, 0.55, 0.7), lamp)
		cyl(p + Vector3.UP * 2.15, 0.8, 0.1, 0.45, stone, 4, PI / 4)

func make_car(lane: float, back: float, speed: float, paint: Color) -> void:
	var root := Node3D.new()
	var model := (load("res://car.glb") as PackedScene).instantiate() as Node3D
	root.add_child(model)
	add_child(root)
	var bounds := AABB()
	var first := true
	for mi in model.find_children("*", "MeshInstance3D", true, false):
		var b: AABB = (model.global_transform.affine_inverse() * mi.global_transform) * mi.get_aabb()
		bounds = b if first else bounds.merge(b)
		first = false
		for s in mi.mesh.get_surface_count():
			var m: Material = mi.mesh.surface_get_material(s)
			if m is BaseMaterial3D and "Paint 1" in m.resource_name:
				var copy := m.duplicate() as BaseMaterial3D
				copy.albedo_color = paint
				mi.set_surface_override_material(s, copy)
	var k := 4.6 / maxf(bounds.size.z, bounds.size.x)
	model.scale = Vector3.ONE * k
	model.position = -Vector3(bounds.get_center().x, bounds.position.y, bounds.get_center().z) * k
	var t := -back / RX
	var pos := point(t, lane)
	cars.append({"node": root, "pos": pos, "head": atan2(0.0, 1.0), "v": 0.0, "top": speed, "lane": lane, "last": t, "turned": -back / RX})

func _ready() -> void:
	sky_and_light()
	scenery()
	make_car(0.0, 0.0, 34.0, Color("c01018"))
	make_car(-4.0, 7.0, 29.0, Color("1347b0"))
	make_car(4.0, 7.0, 30.5, Color("e8a200"))
	make_car(0.0, 13.0, 31.5, Color("1f8a4c"))
	cam = Camera3D.new()
	cam.fov = 68
	cam.far = 600
	cam.current = true
	add_child(cam)
	var layer := CanvasLayer.new()
	add_child(layer)
	hud = Label.new()
	hud.position = Vector2(30, 20)
	hud.add_theme_font_size_override("font_size", 34)
	layer.add_child(hud)
	for b in [["◀", 0.03], ["▶", 0.18], ["BRAKE", 0.70], ["GAS", 0.86]]:
		var l := Label.new()
		l.text = b[0]
		l.add_theme_font_size_override("font_size", 48)
		l.anchor_left = b[1]
		l.anchor_top = 0.84
		layer.add_child(l)

func _input(ev: InputEvent) -> void:
	if ev is InputEventScreenTouch:
		if ev.pressed:
			touches[ev.index] = ev.position
			if finished != "":
				get_tree().reload_current_scene()
		else:
			touches.erase(ev.index)
	elif ev is InputEventScreenDrag:
		touches[ev.index] = ev.position

func _physics_process(dt: float) -> void:
	wait -= dt
	var steer := Input.get_axis("ui_left", "ui_right")
	var gas := Input.get_axis("ui_down", "ui_up")
	var width := get_viewport().get_visible_rect().size.x
	for p in touches.values():
		var x: float = p.x / width
		if x < 0.15: steer = -1.0
		elif x < 0.4: steer = 1.0
		elif x > 0.82: gas = 1.0
		elif x > 0.6: gas = -1.0
	for i in cars.size():
		var c: Dictionary = cars[i]
		var pos: Vector3 = c.pos
		var t := atan2(pos.z / RZ, pos.x / RX)
		if wait <= 0.0:
			if i == 0 and finished == "":
				c.v = clampf(c.v + (gas * (18.0 if gas > 0 else 30.0) - c.v * 0.4) * dt, -8.0, c.top)
				c.head -= steer * 1.7 * clampf(c.v / 10.0, -1.0, 1.0) * dt
			else:
				c.v = move_toward(c.v, c.top, 11.0 * dt)
				var aim := point(t + 12.0 / RX, c.lane) - pos
				c.head = lerp_angle(c.head, atan2(aim.x, aim.z), 5.0 * dt)
			pos += Vector3(sin(c.head), 0, cos(c.head)) * c.v * dt
		var now := atan2(pos.z / RZ, pos.x / RX)
		var near := point(now)
		var off := pos - near
		if off.length() > HALF - 1.2:
			pos = near + off.normalized() * (HALF - 1.2)
			c.v *= 1.0 - 1.5 * dt
		c.turned += angle_difference(c.last, now)
		c.last = now
		c.pos = pos
		c.node.position = pos
		c.node.rotation.y = c.head
	var me: Dictionary = cars[0]
	var place := 1
	for i in range(1, cars.size()):
		if cars[i].turned > me.turned: place += 1
	if finished == "" and me.turned >= TAU * LAPS:
		finished = "FINISH!  Position %d/4\nDobara khelne ke liye tap karo" % place
	var lap := clampi(int(maxf(me.turned, 0.0) / TAU) + 1, 1, LAPS)
	hud.text = finished if finished != "" else ("%d" % ceili(wait) if wait > 0 else "LAP %d/%d   POS %d/4   %d km/h" % [lap, LAPS, place, int(absf(me.v) * 3.6)])
	var fwd := Vector3(sin(me.head), 0, cos(me.head))
	var want: Vector3 = me.pos - fwd * 8.5 + Vector3.UP * 3.2
	cam.position = want if cam.position == Vector3.ZERO else cam.position.lerp(want, 1.0 - exp(-9.0 * dt))
	cam.look_at(me.pos + fwd * 5.0 + Vector3.UP * 1.2)
