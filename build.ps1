param([ValidateSet(0,2,3,4)][int]$Auto = 4, [switch]$Faults, [ValidateSet(50,100,160,250)][int]$Interval = 160,
      [int]$Release = 0, [switch]$Development)
# -Development also builds build/companion-dev.dol, which accepts requests in
# development (BATTLE_DEVELOPMENT; none since V26 became official in M4-B1l, so
# it only has release number 0). It is for tests only, never a release;
# companion.dol is the same with and without the switch.
if ($Development -and $Release -ne 0) { throw '-Development is not for a release: leave -Release at 0' }
$ErrorActionPreference = 'Stop'
$onWindows = $PSVersionTable.PSEdition -eq 'Desktop' -or $IsWindows
$kit = if ($env:DEVKITPRO) { $env:DEVKITPRO } elseif ($onWindows) { 'C:/devkitPro' } else { '/opt/devkitpro' }
if ($onWindows -and $kit -match '^/([a-zA-Z])/(.*)$') { $kit = $Matches[1] + ':/' + $Matches[2] }
$suffix = if ($onWindows) { '.exe' } else { '' }
function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & "$kit/$Tool$suffix" @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited with code $LASTEXITCODE" }
}
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    $arm = @('-mcpu=arm7tdmi','-mthumb','-mthumb-interwork','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections',"-I$kit/libgba/include",'-Iprotocol')
    $ppc = @('-DGEKKO','-mogc','-mcpu=750','-meabi','-mhard-float','-O2','-Wall','-Wextra','-Werror','-ffunction-sections','-fdata-sections',"-I$kit/libogc/include",'-Iprotocol')
    Invoke-Tool devkitARM/bin/arm-none-eabi-g++ ($arm + @('-std=gnu++17','-fno-exceptions','-fno-rtti','-c','gba/main.cpp','-o','build/client.o'))
    Invoke-Tool devkitARM/bin/arm-none-eabi-g++ ($arm + @('-std=gnu++17','-fno-exceptions','-fno-rtti','-c','gba/joybus.cpp','-o','build/gba-joybus.o'))
    Invoke-Tool devkitARM/bin/arm-none-eabi-gcc ($arm + @('-std=c11','-c','protocol/wire.c','-o','build/gba-wire.o'))
    Invoke-Tool devkitARM/bin/arm-none-eabi-gcc ($arm + @('-specs=gba.specs','-Wl,--gc-sections,-Map,build/client.map','build/client.o','build/gba-joybus.o','build/gba-wire.o',"-L$kit/libgba/lib",'-lgba','-o','build/client.elf'))
    Invoke-Tool devkitARM/bin/arm-none-eabi-objcopy @('-O','binary','build/client.elf','build/client.gba')
    Invoke-Tool tools/bin/gbafix @('build/client.gba','-tJOYBUS POC','-cJGCE','-m00')
    Invoke-Tool devkitPPC/bin/powerpc-eabi-gcc ($ppc + @("-DPOC_AUTO=$Auto","-DPOC_FAULTS=$([int]$Faults.IsPresent)","-DPOC_INTERVAL=$Interval",'-std=c11','-Wl,--gc-sections,-Map,build/host.map','gamecube/main.c','gamecube/joybus.c','gamecube/raw_link.c','gamecube/session.c','gamecube/benchmark.c','gamecube/bulk.c','gamecube/sprite.c','protocol/wire.c',"-L$kit/libogc/lib/cube",'-logc','-lm','-o','build/host.elf'))
    Invoke-Tool tools/bin/elf2dol @('build/host.elf','build/host.dol')
    # Phase 2 companion host for pokeemerald-expansion GC Extension Mode.
    $companion = @('gamecube/companion/main.c','gamecube/companion/party_view.c','gamecube/companion/host.c','gamecube/companion/diag.c','gamecube/companion/asset_check.c','gamecube/companion/cache.c','gamecube/companion/render.c','gamecube/companion/battle_view.c','gamecube/presentation/layout.c','gamecube/presentation/assets.c','gamecube/presentation/animation.c','gamecube/presentation/scene.c','gamecube/battle/battle_core.c','gamecube/battle/battle_effects.c','gamecube/battle/battle_abilities.c','gamecube/battle/battle_modifiers.c','gamecube/battle/battle_field.c','gamecube/battle/battle_items.c','gamecube/joybus.c','gamecube/raw_link.c','gamecube/session.c','protocol/wire.c','protocol/message.c','protocol/pkmn_protocol.c','protocol/battle_protocol.c')
    Invoke-Tool devkitPPC/bin/powerpc-eabi-gcc ($ppc + @('-Igamecube',"-DCOMPANION_INTERVAL=$Interval","-DGCX_RELEASE=$Release",'-std=gnu11','-Wl,--gc-sections,-Map,build/companion.map') + $companion + @("-L$kit/libogc/lib/cube",'-logc','-lm','-o','build/companion.elf'))
    Invoke-Tool tools/bin/elf2dol @('build/companion.elf','build/companion.dol')
    if ($Development) {
        Invoke-Tool devkitPPC/bin/powerpc-eabi-gcc ($ppc + @('-Igamecube','-DBATTLE_DEVELOPMENT',"-DCOMPANION_INTERVAL=$Interval",'-DGCX_RELEASE=0','-std=gnu11','-Wl,--gc-sections,-Map,build/companion-dev.map') + $companion + @("-L$kit/libogc/lib/cube",'-logc','-lm','-o','build/companion-dev.elf'))
        Invoke-Tool tools/bin/elf2dol @('build/companion-dev.elf','build/companion-dev.dol')
    }
} finally { Pop-Location }
