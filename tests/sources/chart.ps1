# Carte de test originale LoROM 128 Kio, sans SRAM. Le programme 65C816
# reste en mode émulation (A, X, Y sur 8 bits) et anime une grille de losanges.
param([Parameter(Mandatory)] [string] $Destination)
$ErrorActionPreference = 'Stop'
$bytes = [System.Collections.Generic.List[byte]]::new()
function Write-PpuByte([int]$register,[int]$value) {
    # LDA #value, STA $21xx
    $bytes.AddRange([byte[]](0xa9, $value, 0x8d, $register, 0x21))
}
function Write-PpuWord([int]$value) {
    Write-PpuByte 0x18 ($value -band 255)
    Write-PpuByte 0x19 ($value -shr 8)
}
# SEI, CLD, STZ $4200, STZ $420c (pas d'interruptions ni de HDMA)
$bytes.AddRange([byte[]](0x78,0xd8,0x9c,0x00,0x42,0x9c,0x0c,0x42))
Write-PpuByte 0x00 0x80  # écran éteint pendant les écritures
Write-PpuByte 0x05 0     # mode 0
Write-PpuByte 0x07 4     # carte 32 x 32 au mot VRAM $0400
Write-PpuByte 0x0b 0     # tuiles en VRAM $0000
Write-PpuByte 0x0e 0
Write-PpuByte 0x0e 0
Write-PpuByte 0x21 0     # CGRAM
foreach ($color in 0x18a2,0x30e4,0x37de,0x7fff, 0x0000,0x4504,0x75ed,0x7fbb,
                   0x0000,0x2521,0x4326,0x7ffa, 0x0000,0x4487,0x543b,0x6abf) {
    Write-PpuByte 0x22 ($color -band 255)
    Write-PpuByte 0x22 ($color -shr 8)
}
Write-PpuByte 0x15 0x80  # incrément après l'octet haut
Write-PpuByte 0x16 0
Write-PpuByte 0x17 0
foreach ($line in 0x18e7,0x3cc3,0x7e99,0xff3c,0xff3c,0x7e99,0x3cc3,0x18e7,
                  0x00ff,0x00ff,0x00ff,0x18e7,0x18e7,0x00ff,0x00ff,0x00ff) {
    Write-PpuWord $line
}
Write-PpuByte 0x16 0
Write-PpuByte 0x17 4
for ($j=0; $j -lt 32; ++$j) {
    for ($i=0; $i -lt 32; ++$i) {
        $palette = (($i -shr 2) + ($j -shr 2)) -band 3
        $tile = [int](($i + $j) % 3 -eq 1)
        Write-PpuWord (($palette -shl 10) + $tile)
    }
}
Write-PpuByte 0x2c 1     # BG1
Write-PpuByte 0x00 15    # luminosité normale
$bytes.AddRange([byte[]](0xa2,0))  # LDX #0
$loop = $bytes.Count + 0x8000
# Attendre la prochaine VBlank. INX, TXA, STA $210d, STZ $210d, JMP loop
$bytes.AddRange([byte[]](0xad,0x12,0x42,0x30,0xfb,0xad,0x12,0x42,0x10,0xfb,
    0xe8,0x8a,0x8d,0x0d,0x21,0x9c,0x0d,0x21,0x4c,($loop -band 255),($loop -shr 8)))
$rom = [byte[]]::new(131072)
$bytes.CopyTo($rom,0)
[Text.Encoding]::ASCII.GetBytes('DIAMOND GRID'.PadRight(21)).CopyTo($rom,0x7fc0)
([byte[]](0x20,0,7,0,1,0,0,255,255,0,0)).CopyTo($rom,0x7fd5)
$rom[0x7ffd] = 0x80   # reset $8000
$sum = [int](($rom | Measure-Object -Sum).Sum) -band 0xffff
[BitConverter]::GetBytes([uint16]($sum -bxor 0xffff)).CopyTo($rom,0x7fdc)
[BitConverter]::GetBytes([uint16]$sum).CopyTo($rom,0x7fde)
$stream = [IO.File]::Open($Destination,[IO.FileMode]::CreateNew)
try { $stream.Write($rom,0,$rom.Length) } finally { $stream.Dispose() }
