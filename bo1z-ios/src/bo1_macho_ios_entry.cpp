// BO1 Zombies iOS — Entry point para validacao de executavel Mach-O ARM64 (iPhoneOS)
// Este modulo fornece o ponto de entrada (_main) para a ligacao de executaveis
// nativos Mach-O (MH_EXECUTE) voltados para arm64-apple-ios15.0+

extern "C" int bo1_macho_abi_verify(void);

extern "C" int main(int argc, char** argv) {
    int score = bo1_macho_abi_verify();
    // 16 (hunkHeader_t) + 136 (gentity_s) + 160 (BO1LoadedBrush) + 156 (BO1MapPropBinary) = 468
    if (score == 468) {
        return 0;
    }
    return 1;
}
