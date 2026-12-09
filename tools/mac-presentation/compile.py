"""Regenerate both SPIR-V headers from the Mac presentation shader."""
import pathlib, subprocess, struct, sys, tempfile

directory = pathlib.Path(__file__).resolve().parent
target = pathlib.Path(sys.argv[1]) / "src/gpu/xenos/host/shaders/vulkan_spirv"
with tempfile.TemporaryDirectory() as temp:
    for variant in ("Bilinear", "BilinearDither"):
        shader = (directory / "present.frag").read_text()
        name = "guest_output_bilinear_ps.h"
        if variant.endswith("Dither"):
            name = "guest_output_bilinear_dither_ps.h"
            shader = shader.replace("#version 450", "#version 450\n#define DITHER\n" +
                                    (directory / "dither.glsl").read_text())
        src = pathlib.Path(temp) / "present.frag"
        spirv = src.with_suffix(".spv")
        src.write_text(shader)
        subprocess.run(["glslangValidator","-V","-Os",str(src),"-o",str(spirv)],check=True)
        subprocess.run(["spirv-val",str(spirv)],check=True)
        words = [f"0x{x:08X}" for x, in struct.iter_unpack("<I",spirv.read_bytes())]
        lines = [", ".join(words[i:i+8]) for i in range(0,len(words),8)]
        (target/name).write_text('#include <rex/types.h>\nconst u32 kGuestOutput'+variant+
                                 'PS[] = {\n'+',\n'.join(lines)+'\n};\n')
