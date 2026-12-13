from pathlib import Path
import sys

module = Path(sys.argv[1]).read_bytes()
Path(sys.argv[2]).write_text("static const unsigned char module_bytes[] = {\n" +
    "\n".join(",".join(map(str, module[i:i+24])) + "," for i in range(0, len(module), 24)) + "\n};\n")
