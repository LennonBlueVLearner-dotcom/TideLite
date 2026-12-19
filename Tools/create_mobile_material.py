"""Run in the editor, or a Python commandlet with -AllowCommandletRendering."""
import unreal as ue
import math
import os
import random
import struct
import tempfile


FOLDER = "/Game/TideLite"
NAME = "M_TideLite"
MEL = ue.MaterialEditingLibrary


def make_detail():
    # Bake a periodic field offline. R = capillary slope, G = foam breakup.
    # Only one bilinear lookup is needed in the pixel shader.
    asset_path = FOLDER + "/T_TideRipple"
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    if assets.does_asset_exist(asset_path):
        return assets.load_asset(asset_path)
    n = 256
    rng = random.Random(6237)
    tau = math.tau
    lut = [math.sin(i*tau/1024) for i in range(1024)]
    def waves(components):
        return [(rng.randint(-fx,fx)*4, rng.randint(fy//2,fy)*4,
                 rng.randrange(1024), weight) for fx,fy,weight in components for _ in range(6)]
    long = waves([(4,9,.35),(8,19,.3),(15,34,.25),(28,52,.19)])
    short = waves([(13,11,.4),(28,29,.3),(51,45,.22),(91,83,.19)])
    data = bytearray(struct.pack("<BBBHHBHHHHBB",0,0,2,0,0,0,0,0,n,n,24,32))
    def encode(value):
        return max(0,min(255,int(128+69*value)))
    for j in range(n):
        for i in range(n):
            x = i + int(3*lut[(8*j+4*i)&1023])
            y = j + int(4*lut[(12*i-4*j)&1023] + 2*lut[(16*j+8*i)&1023])
            r = sum(w*lut[(x*a+y*b+p)&1023] for a,b,p,w in long)
            g = sum(w*lut[(i*a+j*b+p)&1023] for a,b,p,w in short)
            data.extend((0,encode(g),encode(r)))
    # Keep the generated source under the project so import metadata can be relative.
    saved = ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())
    os.makedirs(saved, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=saved) as temp:
        filename = os.path.join(temp, "T_TideRipple.tga").replace("\\", "/")
        with open(filename,"wb") as f:
            f.write(data)
        task = ue.AssetImportTask()
        for key,value in dict(filename=filename, automated=True, destination_path=FOLDER,
                              replace_existing=False, save=False).items():
            task.set_editor_property(key,value)
        ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        texture = assets.load_asset(asset_path)
        if not texture:
            raise RuntimeError("Failed to import ripple mask")
        texture.set_editor_property("srgb",False)
        texture.set_editor_property("compression_settings",ue.TextureCompressionSettings.TC_MASKS)
        if not assets.save_loaded_asset(texture,False):
            raise RuntimeError("Could not save ripple mask")
    return texture


def build_graph(material, detailed=False):
    def node(kind, x, y, **properties):
        cls = getattr(ue, "MaterialExpression" + kind)
        expr = MEL.create_material_expression(material, cls, x, y)
        if not expr:
            raise RuntimeError("Failed to create " + kind)
        for prop, value in properties.items():
            expr.set_editor_property(prop, value)
        return expr

    def wire(source, dest, pin="", output=""):
        if not MEL.connect_material_expressions(source, output, dest, pin):
            inputs = getattr(MEL, "get_material_expression_input_names", lambda _: ())
            outputs = getattr(MEL, "get_material_expression_output_names", lambda _: ())
            raise RuntimeError(
                f"Failed to connect {source.get_name()}.{output or 'first'}"
                f" to {dest.get_name()}.{pin or 'first'}. "
                f"Available outputs {list(outputs(source))}, inputs {list(inputs(dest))}"
            )
        return dest

    def pair(kind, a, b, x, y):
        dest = node(kind, x, y)
        wire(a, dest, "A")
        return wire(b, dest, "B")

    def vector(label, rgb, x, y):
        return node("VectorParameter", x, y, parameter_name=label,
                    group="TideLite", default_value=ue.LinearColor(*rgb, 1.0))

    # The mesh supplies the normals. No normal map, world-position offset
    # or extra scene buffers are needed. Vertex alpha is a height mask.
    trough = vector("Trough", (0.004, 0.035, 0.085), -2060, -960)
    crest = vector("Crest", (0.013, 0.255, 0.284), -2060, -670)
    normal = node("PixelNormalWS", -2450, -90)
    vertex = node("VertexColor", -3200, -620)
    water = pair("LinearInterpolate", trough, crest, -1570, -765)
    if detailed:
        uv = node("TextureCoordinate", -4090, -1270, u_tiling=1.8, v_tiling=1.8)
        pan = wire(uv,node("Panner",-3810,-1260,speed_x=.022,speed_y=.044,
                            fractional_part=True),"Coordinate")
        tex = node("TextureSample", -3480,-1260, texture=make_detail(),
                   sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
        wire(pan,tex,"UVs")
        ripple = wire(tex,node("Subtract",-3140,-1210,const_b=.5),"A","R")
        micro = wire(ripple,node("Multiply",-2900,-1160,const_b=.22),"A")
        key = vector("SlopeContrast",(-1.85,-1.32,0),-3150,-930)
        slope = pair("DotProduct", normal, key, -2840,-800)
        light = pair("Add", slope, micro,-2540,-865)
        shade = wire(vertex, node("Add",-2320,-790),"A","A")
        wire(light,shade,"B")
        wire(wire(shade,node("Saturate",-2060,-740)),water,"Alpha")
    else:
        wire(vertex, water, "Alpha", "A")
    view = node("CameraVectorWS", -2450, 60)
    facing = pair("DotProduct", normal, view, -2190, -60)
    cosine = wire(facing, node("Saturate", -1970, -60))
    rim = wire(cosine, node("OneMinus", -1760, -60))
    fresnel = pair("Multiply", rim, rim, -1540, -60)
    sky = vector("Sky", (0.25, 0.55, 0.73), -1360, -435)
    sea = pair("LinearInterpolate", water, sky, -1030, -475)
    wire(fresnel, sea, "Alpha")

    # A soft directional glint. Two squarings sharpen the lobe without pow().
    reflection = node("ReflectionVectorWS", -2700, 350)
    sun = vector("SunDirectionWS", (-.36,-.69,.63) if detailed else (0.78, 0.21, 0.59), -2940, 570)
    direction = wire(sun, node("Normalize", -2640, 600))
    align = pair("DotProduct", reflection, direction, -2420, 370)
    if detailed:
        rough = wire(ripple,node("Multiply",-2530,190,const_b=.117),"A")
        align = pair("Add",align,rough,-2300,155)
    bias = wire(align, node("Subtract", -2210, 370, const_b=0.935 if detailed else .92), "A")
    gain = wire(bias, node("Multiply", -2010, 370, const_b=12.5), "A")
    lobe = wire(gain, node("Saturate", -1800, 370))
    squared = pair("Multiply", lobe, lobe, -1610, 370)
    glint = pair("Multiply", squared, squared, -1420, 370)
    tint = vector("SunTint", (.56,.59,.58) if detailed else (0.83, 0.77, 0.62), -1470, 590)
    sparkle = pair("Multiply", glint, tint, -1110, 385)
    surface = pair("Add", sea, sparkle, -780, -345)

    foam = vector("Foam", (0.75, 0.91, 0.94), -810, -85)
    result = pair("LinearInterpolate", surface, foam, -420, -235)
    if detailed:
        # Multiplication ensures an undisturbed patch has exactly zero foam.
        grain = wire(tex,node("Multiply",-2100,930,const_b=2.15),"A","G")
        cut = wire(grain,node("Subtract",-1830,930,const_b=.15),"A")
        bubbles = wire(vertex,node("Multiply",-1440,940),"B","B")
        wire(cut,bubbles,"A")
        wire(wire(bubbles,node("Saturate",-950,900)),result,"Alpha")
    else:
        wire(vertex, result, "Alpha", "B")
    if not MEL.connect_material_property(result, "", ue.MaterialProperty.MP_EMISSIVE_COLOR):
        raise RuntimeError("Could not connect Emissive Color. Check the material settings.")


def build_props(material):
    vertex = MEL.create_material_expression(material, ue.MaterialExpressionVertexColor, -320, 0)
    if not vertex or not MEL.connect_material_property(vertex, "", ue.MaterialProperty.MP_EMISSIVE_COLOR):
        raise RuntimeError("Could not connect the showcase model vertex colors.")


def compile_and_check(material, path):
    # Keep the traditional Unlit root. UE 5.9 handles Substrate conversion at
    # compile time, so the generated assets can still use either project setting.
    errors = MEL.recompile_material(material)
    if errors is None:  # UE 5.5/5.6 return void and may still be compiling.
        ue.log(f"TideLite requested compilation of {path}. Check the Material Editor for errors.")
        return
    if len(errors):
        raise RuntimeError(f"TideLite shader compilation failed for {path}: " + " | ".join(errors))
    if not MEL.get_material_property_input_node(material, ue.MaterialProperty.MP_EMISSIVE_COLOR):
        raise RuntimeError(f"TideLite missing Emissive Color input after compilation of {path}")
    # These are counts from the active editor RHI, never Android benchmark numbers.
    stats = MEL.get_statistics(material)
    ue.log(f"TideLite editor RHI for {path}, "
           f"VS instructions={stats.num_vertex_shader_instructions}, "
           f"PS instructions={stats.num_pixel_shader_instructions}, "
           f"VS texture samples={stats.num_vertex_texture_samples}, "
           f"PS texture samples={stats.num_pixel_texture_samples}")


def create_material(name, build):
    path = FOLDER + "/" + name
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    if assets.does_asset_exist(path):
        ue.log_warning(f"TideLite left existing asset unchanged: {path}")
        return
    if not assets.does_directory_exist(FOLDER) and not assets.make_directory(FOLDER):
        raise RuntimeError("Could not create " + FOLDER)
    tools = ue.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset(name, FOLDER, ue.Material, ue.MaterialFactoryNew())
    if not material:
        raise RuntimeError("Could not create " + path)
    material.set_editor_property("blend_mode", ue.BlendMode.BLEND_OPAQUE)
    material.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", False)
    build(material)
    compile_and_check(material, path)
    if not assets.save_loaded_asset(material, False):
        raise RuntimeError("Could not save " + path)
    ue.log(f"TideLite saved {path}")


create_material(NAME, build_graph)
create_material("M_TideLiteProps", build_props)
create_material("M_TideLiteSurf", lambda material: build_graph(material, True))
