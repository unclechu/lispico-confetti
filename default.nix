{ pkgs ? import <nixpkgs> {}
}:

let
  shell = pkgs.mkShell {
    packages = [
      # Capturing terminal screen
      pkgs.asciinema
      pkgs.asciinema-agg

      pkgs.gifsicle

      pkgs.jq
    ];
  };
in

shell
