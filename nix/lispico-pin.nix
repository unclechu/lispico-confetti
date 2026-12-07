rec {
  commit = "252d457db241fa8447a36f4ffbfb975e13bb0540";
  hash = "sha256:00sfjc6vblm18wf55l11whxdslqx80i7cn1rw3q666w0mwkdri84";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
