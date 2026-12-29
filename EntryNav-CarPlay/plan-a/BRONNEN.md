# Bronnen voor de testcode

De drie bestanden in upstream komen uit [valinet/nbt-aacp](https://github.com/valinet/nbt-aacp/tree/main/src/carplay). De Git-objecten zijn gecontroleerd op 17 december 2026.

- cp.h — da46611b7ccc1ae66b1ccf2acff41d6cb5795a1d
- cp_input.c — e87658b5af7c8084fb7cad8a30c2449ad9d6d2f6
- cp_annexb.h — e87e8d02c2e79a98e930927ca7485edfa496e098

De proef gebruikt de code voor invoer en video zonder aanpassingen. De Linux USB-module in de map linux vervangt de QNX-laag voor een deel van de functies. De nieuwe code in deze proef valt onder GPL-3.0-only. Zie ../linux/COPYING en de [oorspronkelijke kennisgeving](https://github.com/valinet/nbt-aacp/blob/main/NOTICE.md#gplv3-parts).

Copyright (C) 2026 Valentin Radu

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation, version 3.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Additional permission under GNU GPL version 3 section 7: If you modify this program, or any covered work, by linking
or combining it with the libraries of the BMW NBT head unit (its operating system and its NVIDIA multimedia and
window libraries, such as `libnmsdk.so`, `libKD.so` and `libwal_nvidia.so`, and the libraries they use), containing
parts covered by the terms of their own licenses, the licensors of this program grant you additional permission to
convey the resulting work. Corresponding Source for a non-source form of such a combination shall not include the
source code for the parts of those libraries.
