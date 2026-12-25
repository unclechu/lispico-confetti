{ pkgs ? import <nixpkgs> {}
}:

pkgs.mkShell {
  packages = [
    pkgs.ffmpeg # ffplay
    pkgs.alsa-utils # aplay
  ];
}
