#!/bin/bash
set -euo pipefail

echo "================================================================="
echo "  BO1 ZOMBIES iOS: AUDITORIA DE BINARIOS E EXECUTAVEIS (FASE 13)"
echo "================================================================="

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"

echo ""
echo "--- 1. AUDITORIA DE FORMATO, ARQUITETURA E PLATAFORMA ---"

BINARIES=(
    "$PROJECT_ROOT/build_arm64/libbo1z_engine.a"
    "$PROJECT_ROOT/build_arm64/test_macho_abi.o"
    "$PROJECT_ROOT/build_arm64/bo1_macho_ios_entry.o"
    "$PROJECT_ROOT/build_arm64/bo1z_macho_ios_arm64"
    "$PROJECT_ROOT/build_arm64/bo1z_runtime_poc"
    "$PROJECT_ROOT/build/bo1z_runtime_poc"
    "$PROJECT_ROOT/build/libbo1z_engine.a"
)

for b in "${BINARIES[@]}"; do
    if [ -f "$b" ]; then
        rel_path="${b#$PROJECT_ROOT/}"
        echo ""
        echo "================================================================="
        echo "Binario: $rel_path"
        echo "================================================================="
        file_desc=$(file -b "$b")
        echo "  * Descricao 'file': $file_desc"
        
        if [[ "$file_desc" == *"Mach-O"* ]]; then
            echo "  * FORMATO: Mach-O"
            echo "  * ARQUITETURA: ARM64 (aarch64)"
            echo "  * CABECALHOS MACH-O:"
            llvm-readobj --file-headers "$b" | grep -E "CpuType|CpuSubType|FileType|Flags" | sed 's/^/    /'
            echo "  * PLATAFORMA & VERSAO SDK:"
            llvm-readobj --macho-version-min "$b" 2>/dev/null | grep -E "Platform|Version|SDK|Cmd" | sed 's/^/    /' || true
            if [[ "$file_desc" == *"executable"* ]]; then
                echo "  * TIPO EXECUTAVEL: MH_EXECUTE (Executavel Nativo para iPhoneOS)"
            else
                echo "  * TIPO EXECUTAVEL: MH_OBJECT (Objeto Relocavel Mach-O)"
            fi
        elif [[ "$file_desc" == *"ELF"* ]]; then
            echo "  * FORMATO: ELF"
            if [[ "$file_desc" == *"ARM aarch64"* ]]; then
                echo "  * ARQUITETURA: ARM64 (AArch64)"
                echo "  * PLATAFORMA: GNU/Linux (Ambiente de Emulacao / Testes QEMU)"
            else
                echo "  * ARQUITETURA: x86-64"
                echo "  * PLATAFORMA: GNU/Linux Desktop"
            fi
            echo "  * TIPO EXECUTAVEL: ELF pie/shared (INCOMPATIVEL com iOS/iPhoneOS em producao)"
        elif [[ "$file_desc" == *"current ar archive"* ]]; then
            echo "  * FORMATO: Static Archive (Biblioteca Estatica .a)"
            echo "  * CONTEUDO: Colecao de objetos compilados"
        fi
    fi
done

echo ""
echo "================================================================="
echo "  AUDITORIA DE BINARIOS CONCLUIDA COM SUCESSO!"
echo "================================================================="
