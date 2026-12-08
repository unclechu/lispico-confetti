rec {
  commit = "0ae04c0b56029b51f6bdc353b9775e74bf181c27";
  hash = "sha256:0s5waccpby72ddwfn3zc1cwpcyiv9mqja1zmvj9srx3nknkkdl0h";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
