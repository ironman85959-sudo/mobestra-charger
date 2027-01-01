extends Node3D
# graphics effects; SSAO, SSIL, SSR aur volumetric fog sirf Forward+ (PC) par chalte hain
var mirror := SubViewport.new()
var mirror_cam := Camera3D.new()

func setup(e: Environment, sun: DirectionalLight3D) -> void:
	e.ssao_enabled = true
	e.ssil_enabled = true
	e.ssr_enabled = true
	e.volumetric_fog_enabled = true
	e.volumetric_fog_density = 0.008
	e.adjustment_enabled = true
	e.adjustment_contrast = 1.08
	e.adjustment_saturation = 1.08
	sun.light_angular_distance = 1.5
	sun.shadow_blur = 1.5

func _ready() -> void:
	add_child(mirror)
	mirror.add_child(mirror_cam)
	mirror_cam.cull_mask = 1
	mirror_cam.far = 600
	var water := ShaderMaterial.new()
	water.shader = load("res://water.gdshader")
	water.set_shader_parameter("mirror", mirror.get_texture())
	var plane := PlaneMesh.new()
	plane.size = Vector2(90, 180)
	var pond := MeshInstance3D.new()
	pond.mesh = plane
	pond.material_override = water
	pond.position = Vector3(150, -0.05, 0)
	pond.layers = 2
	add_child(pond)
	# hawa mein udti sakura pattiyaan
	var petals := CPUParticles3D.new()
	var quad := QuadMesh.new()
	quad.size = Vector2(0.14, 0.1)
	var pink := StandardMaterial3D.new()
	pink.albedo_color = Color("f2a7bd")
	pink.cull_mode = BaseMaterial3D.CULL_DISABLED
	quad.material = pink
	petals.mesh = quad
	petals.amount = 600
	petals.lifetime = 7.0
	petals.preprocess = 7.0
	petals.emission_shape = CPUParticles3D.EMISSION_SHAPE_BOX
	petals.emission_box_extents = Vector3(100, 5, 65)
	petals.gravity = Vector3(0.4, -0.5, 0.2)
	petals.particle_flag_rotate_y = true
	petals.angle_max = 360
	petals.position.y = 7
	add_child(petals)
	var layer := CanvasLayer.new()
	layer.layer = 0
	add_child(layer)
	var rect := ColorRect.new()
	rect.set_anchors_preset(Control.PRESET_FULL_RECT)
	rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var grain := ShaderMaterial.new()
	grain.shader = load("res://grain.gdshader")
	rect.material = grain
	layer.add_child(rect)

func _process(_dt: float) -> void:
	var cam := get_viewport().get_camera_3d()
	if cam == null: return
	mirror.size = get_viewport().get_visible_rect().size / 2
	var p := cam.global_position
	var f := -cam.global_basis.z
	mirror_cam.fov = cam.fov
	mirror_cam.position = Vector3(p.x, -0.1 - p.y, p.z)
	mirror_cam.look_at(mirror_cam.position + Vector3(f.x, -f.y, f.z))
