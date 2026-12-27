# Vendored OpenOSV core

Upstream: https://github.com/biancasutcliffecode/OpenOSV (Apache-2.0), commit e67082d4f1efecfeaa2017b3d86ab1e423a758a3.

Only the `core`, `container`, `meta` and `geom` modules are copied. They read .osv
containers, decode DJI camera metadata and hold the lens maths. Keep local changes
small and list them here so upstream updates stay easy to take.

Local changes: file names in messages are written as UTF-8 (`utf8Name` in
`MappedFile.h`). Before, opening a file named in another script ended the program on Windows.
