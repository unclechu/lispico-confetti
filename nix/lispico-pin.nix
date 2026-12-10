rec {
  commit = "79b9ba92b0b8d5d1e383a0f38f87ece7995dab14";
  hash = "sha256:1c0km1hpx4w5f5a5z75dxxybbc9khhxi0lb7yx5c3vkmli0yajyb";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
