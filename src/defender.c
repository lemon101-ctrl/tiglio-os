/* Tiglio Defender: controlla i file prima che vengano salvati o avviati.
   Firme note (impronta SHA-256 e il file di prova EICAR), comportamenti tipici
   dei programmi dannosi e programmi .tig rovinati. Non e' un antivirus
   commerciale: riconosce solo cio' che e' descritto qui.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

int defender_on = 1;

static const char *const blocked[] = {
    "275a021bbfb6489e54d471899f7db9d1663fc695ec2fe2a2c4538aabf651fd0f",    /* EICAR */
};

/* Funzioni di Windows che insieme fanno pensare a un programma che spia o si inietta. */
static const char *const suspicious[] = {
    "WriteProcessMemory", "CreateRemoteThread", "VirtualAllocEx", "SetWindowsHookEx", "GetAsyncKeyState",
    "NtUnmapViewOfSection", "URLDownloadToFile", "vssadmin delete shadows", "bcdedit /set", "wbadmin delete",
    "cipher /w", "IsDebuggerPresent", "AdjustTokenPrivileges", "RegSetValueEx", "CryptEncrypt"
};

static int contains(const u8 *d, int len, const char *s)
{
    int n = str_len(s), i, j;
    for (i = 0; i + n <= len; i++) {
        if (d[i] != (u8)s[0]) continue;
        for (j = 1; j < n && d[i + j] == (u8)s[j]; j++) ;
        if (j == n) return 1;
    }
    return 0;
}

/* 1 se il file e' pericoloso o rovinato; in why il motivo. */
int defender_check(const u8 *d, int len, char *why, int max)
{
    char hash[65];
    int i, hits = 0;
    why[0] = 0;
    if (len <= 0) return 0;
    sha256_hex(d, len, hash);
    for (i = 0; i < (int)(sizeof(blocked) / sizeof(blocked[0])); i++)
        if (str_eq(hash, blocked[i])) {
            str_copy(why, T("Minaccia nota (firma conosciuta)", "Known threat (known signature)"), max);
            return 1;
        }
    if (contains(d, len > 4096 ? 4096 : len, "EICAR-STANDARD-ANTIVIRUS-TEST-FILE")) {
        str_copy(why, T("File di prova antivirus EICAR", "EICAR antivirus test file"), max);
        return 1;
    }
    for (i = 0; i < (int)(sizeof(suspicious) / sizeof(suspicious[0])); i++)
        if (contains(d, len, suspicious[i])) hits++;
    if (hits >= 3) {
        str_copy(why, T("Comportamento sospetto: spia o modifica altri programmi", "Suspicious behaviour: spies on or changes other programs"), max);
        return 1;
    }
    if (len >= 16 && d[0] == 'T' && d[1] == 'I' && d[2] == 'G' && d[3] == '2') {
        u32 image = (u32)d[4] | (u32)d[5] << 8 | (u32)d[6] << 16 | (u32)d[7] << 24;
        u32 mem = (u32)d[8] | (u32)d[9] << 8 | (u32)d[10] << 16 | (u32)d[11] << 24;
        u32 entry = (u32)d[12] | (u32)d[13] << 8 | (u32)d[14] << 16 | (u32)d[15] << 24;
        if (!image || image > (u32)len - 16 || mem < image || mem > 0x800000 || entry >= image) {
            str_copy(why, T("Programma .tig rovinato", "Damaged .tig program"), max);
            return 1;
        }
    }
    return 0;
}
