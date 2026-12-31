#!/bin/bash
# get-gpu-files.sh GAMEDIR [--list]: looks which graphics card is in this PC and fetches the files its maker publishes for
# upscaling, frame generation and low latency into GAMEDIR, which is <game>/Data/F4SE/Plugins/Afterglow. Nothing of another maker's that the card has no use for.
#   AMD     FSR upscaling and frame generation (Ray Regeneration too on Radeon RX 9000). Anti-Lag 2 is in the driver.
#   NVIDIA  DLSS upscaling, Ray Reconstruction, frame generation. Reflex is in the driver. Cards before the RTX 40 have no
#           DLSS frame generation, cards before the RTX 20 no DLSS: they get AMD's FSR for that, which runs on every maker's cards.
#   Intel   XeSS (upscaling and frame generation), XeLL (low latency), and AMD's FSR to choose from.
# Every file comes from its maker's own GitHub repository at a fixed version and is checked against that repository's
# fingerprint before it is put in place. A file that is there already is left alone, whatever its version.
# --list: only say what would be fetched. AFTERGLOW_GPU=amd|nvidia|intel: do not look, take this one.
# Needs bash, curl, sha1sum. Exit code 0 also when a download failed: the game runs without, with fewer choices.
game=${1:?usage: get-gpu-files.sh GAMEDIR [--list]}; list=; [ "$2" = --list ] && list=1
[ -d "$game" ] || { echo "no such folder: $game"; exit 1; }
AMD=https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin
NV=https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel
XE=https://raw.githubusercontent.com/intel/xess/v3.0.2/bin

# The card: own cards before the ones built into a processor. Prints: maker, PCI address.
find_card() {
  local d v addr vram score best=0 out=
  for d in "${AFTERGLOW_SYS:-/sys/class/drm}"/card*/device; do
    [ -r "$d/vendor" ] || continue; v=$(<"$d/vendor"); addr=$(basename "$(readlink -f "$d")"); score=0
    case $v in
      0x10de) v=nvidia score=100;;
      0x1002) v=amd; vram=$(cat "$d/mem_info_vram_total" 2>/dev/null || echo 0); [ "$vram" -ge 3000000000 ] && score=100 || score=20;;
      0x8086) v=intel; case $addr in 0000:00:*) score=10;; *) score=90;; esac;;
      *) continue;;
    esac
    [ $score -gt $best ] && { best=$score; out="$v $addr"; }
  done
  echo "$out"
}
read -r maker addr <<< "$(find_card)"; [ -n "$AFTERGLOW_GPU" ] && maker=$AFTERGLOW_GPU addr=
name=$AFTERGLOW_GPU_NAME; [ -z "$name" ] && [ -n "$addr" ] && name=$(lspci -s "$addr" 2>/dev/null | sed 's/^[^:]*:[^:]*: //')

files=()   # name | bytes | fingerprint (git blob) | address
fsr_base=("amd_fidelityfx_loader_dx12.dll|39184|f1afee09dd3bcded005c722b1e94befb3ee3f9e6|$AMD")
fsr_up=("amd_fidelityfx_upscaler_dx12.dll|57664272|6d01d9f52c412fc336350f04e948eb1bee196a38|$AMD")
fsr_fg=("amd_fidelityfx_framegeneration_dx12.dll|29679376|445674331676665f18b5acd1b3c8621629cb0e75|$AMD")
case $maker in
  amd)    files=("${fsr_base[@]}" "${fsr_up[@]}" "${fsr_fg[@]}")
          [[ $name =~ Navi\ 4[0-9] || $name =~ RX\ 9[0-9]{3} ]] && files+=("amd_fidelityfx_denoiser_dx12.dll|8993552|44b7655a740017a087c745966d98a6a834e59f12|$AMD");;
  nvidia) [[ $name =~ GTX|GT\ [0-9]|TITAN\ X|MX[0-9] ]] || files=("nvngx_dlss.dll|58956912|23c4672e4a31ef303e8f98ff4f0d146bd1718ccf|$NV" "nvngx_dlssd.dll|48343664|36efb7890a7f5754935647c6b3510e21a096512f|$NV")
          if [[ $name =~ RTX\ ([4-9]0[0-9]{2}) ]]; then files+=("nvngx_dlssg.dll|7506544|71b8070cdced79e8df3414060337c84d91e38422|$NV"); fi
          # FSR as well where DLSS cannot do it all, and for an Afterglow.dll built without NVIDIA's SDK (which cannot use the files above)
          if ! [[ $name =~ RTX\ [4-9]0[0-9]{2} ]] || ! grep -qa NVSDK_NGX "$game/../Afterglow.dll" 2>/dev/null; then files+=("${fsr_base[@]}" "${fsr_up[@]}" "${fsr_fg[@]}"); fi;;
  intel)  files=("libxess.dll|77795704|548837c12b215d189884d54db0a480cd3bf2bfd1|$XE" "libxess_fg.dll|22957432|57a5da469d79e8dceea6af01961030219d391cdf|$XE" "libxell.dll|415368|c321c6c6cd148dc614e6a339a27976ce0874d2e7|$XE" "${fsr_base[@]}" "${fsr_up[@]}" "${fsr_fg[@]}");;
  *)      echo "Graphics card: not recognised; nothing fetched (AFTERGLOW_GPU=amd|nvidia|intel names it)"; exit 0;;
esac
echo "Graphics card: $maker${name:+ ($name)}"
need=(); total=0
for f in "${files[@]}"; do IFS='|' read -r n size _ _ <<< "$f"; [ -s "$game/$n" ] || { need+=("$f"); total=$((total + size)); }; done
[ ${#need[@]} -eq 0 ] && { echo "  its files are all here"; exit 0; }
echo "  to fetch: ${#need[@]} file(s), $(((total + 524288) / 1048576)) MB, from the maker's own GitHub pages (their licences apply)"
for f in "${need[@]}"; do IFS='|' read -r n size sum url <<< "$f"
  if [ -n "$list" ]; then echo "    $n  $size bytes  $url/$n"; continue; fi
  echo "    $n ($(((size + 524288) / 1048576)) MB)"; part="$game/$n.part"
  curl -fL --retry 2 --connect-timeout 15 --progress-bar -o "$part" "$url/$n" || { echo "    could not be fetched; the game runs without it"; rm -f "$part"; continue; }
  got=$({ printf 'blob %s\0' "$(stat -c %s "$part")"; cat "$part"; } | sha1sum | cut -d' ' -f1)
  if [ "$got" = "$sum" ]; then mv "$part" "$game/$n"; else echo "    does not match its fingerprint: thrown away"; rm -f "$part"; fi
done
exit 0
