rec {
  commit = "fe14c3a67130a471d5cc658c6abf32dc84fec27f";
  hash = "sha256:1nb27sqf64gx7h4z3xzvczqc1ymyf64p1fyqp108q9iqzjdj4fjl";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
