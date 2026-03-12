# Coding And Encoding Standard

## 1) File Encoding
- Source files (`*.c`, `*.h`) use `GBK/GB2312` in current project baseline.
- Keep line endings as `CRLF` for this project.
- Avoid mixed encodings (GBK + UTF-8) in one repository.

## 2) Log / CLI Text
- Prefer ASCII for bootloader serial logs.
- If Chinese output is required, ensure terminal and toolchain are configured for GBK/GB2312.
- Do not keep garbled legacy strings in `printf`.

## 3) C Style
- Use 4 spaces for indentation in new/modified code.
- One responsibility per function.
- Keep state-machine transitions explicit and local.
- Validate protocol headers before data access.

## 4) Comment Rules
- Comments should explain intent, not obvious syntax.
- For critical paths (boot jump, resume metadata, protocol parser), keep short and precise comments near the logic.

## 5) Safety Rules
- Any persistent metadata write (EEPROM/Flash) should avoid blocking the ACK critical path.
- Boot jump must validate both MSP and reset vector.
- Resume metadata invalid => stay in bootloader, do not jump app.
