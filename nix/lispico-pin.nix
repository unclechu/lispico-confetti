let
  commit = "286865328e5efecb3741d22d493198a102f30b54";
  hash = "sha256:1vg5bvpj0plzqqavg2sblpf0q0cc2qjpqks19xv5h0ip5hv63445";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
