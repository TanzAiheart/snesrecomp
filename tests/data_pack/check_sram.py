"""Compile the actual SRAM routines without the unrelated full runner graph."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / 'runner/src/common_rtl.c').read_text(encoding='utf-8')
core = root / 'external/shared-cores/recomp-persistence-core'


def function(name):
    start = source.index(name)
    start = source.rfind('\n', 0, start) + 1
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


# The atomic-publish helpers live with the snapshot writer; the whole
# save-root/SRAM section (roots, slot paths, legacy migration, exact-size
# read with .bak recovery, backup-copy write) is one contiguous block.
parts = [function('static bool rtl_sync_parent_dir('),
         function('static bool rtl_publish_file('),
         source[source.index('static char s_save_root['):
                source.index('static const uint8 *SimpleHdma_GetPtr(')]]
prefix = ('#include "common_rtl.h"\n#include "common_cpu_infra.h"\n'
          '#include "save_state_slots.h"\n'
          '#include <recomp_persistence/atomic_file.h>\n#include <errno.h>\n'
          '#ifdef _WIN32\n#include <io.h>\n#include <direct.h>\n#else\n'
          '#include <fcntl.h>\n#include <unistd.h>\n#include <sys/stat.h>\n'
          '#endif\n#define RTL_SAV_MAX_SIZE (16u * 1024u * 1024u)\n'
          'uint8 *g_sram; int g_sram_size; const RtlGameInfo *g_rtl_game_info;\n')
with tempfile.TemporaryDirectory(prefix='sram-check-') as temp:
    temp = Path(temp)
    (temp / 'sram.c').write_text(prefix + '\n'.join(parts),
                                 encoding='utf-8', newline='\n')
    exe = temp / 'check.exe'
    subprocess.run([sys.argv[1], '-std=c11', '-D_POSIX_C_SOURCE=200809L',
                    '-I' + str(root / 'runner/src'),
                    '-I' + str(core / 'include'),
                    str(core / 'src/atomic_file.c'),
                    str(root / 'tests/data_pack/sram_test.c'),
                    str(temp / 'sram.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], cwd=temp, check=True)
