# BSA: what to look inside with (debug / manual inspection)

Until tes3tool can read BSA, for checking paths like `Meshes\...\something.nif` and extracting a couple of files you can use:

- **Bethesda Archive Extractor (BAE)** and other BSA GUI managers - convenient for manual browsing and extraction.
- **OpenMW bsatool** - part of the OpenMW ecosystem; there are also standalone implementations (including Rust).

This is a "debug option" for the future; the pipeline will later get its own BSA support in tools/tes3tool.
