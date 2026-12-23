"""Emit GLES 3.0 sources and sampler bindings from the engine shaders."""
from pathlib import Path
import json
import re

print('static const struct { const unsigned char *key; const char *src, *names[8]; } esSources[] = {')
for path in sorted(Path('shaders').glob('gpu*/*')):
    if path.suffix not in ('.vert', '.frag'):
        continue
    # PAL_HD_UPSCALE is HarmonyOS-only. Its textureGather requires ES 3.1.
    if path.name == 'sgsr.frag':
        continue
    code = path.read_text()
    names = re.findall(r'binding = (\d+)\) uniform sampler2D (\w+)', code)
    code = code.replace('#version 450', '#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;')
    code = re.sub(r'layout\(set = 2, binding = \d+\) ', '', code)
    code = re.sub(r'layout\(set = [13], binding = 0\)', 'layout(std140)', code)
    varying = 'out' if path.suffix == '.vert' else 'in'
    code = re.sub(r'layout\(location = \d+\) (?=(flat )?' + varying + ' )', '', code)
    code = code.replace('gl_VertexIndex', 'gl_VertexID')
    if path.suffix == '.vert':
        # GL row zero represents logical top throughout. Only presentation flips.
        code = code[:code.rindex('}')] + 'gl_Position.y = -gl_Position.y;\n}'
    print('{', path.name.replace('.', '_') + '_spv,', json.dumps(code, ensure_ascii=False), ', {',
          ','.join(f'[{i}]="{name}"' for i, name in names), '} },')
print('};')
