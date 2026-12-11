rec {
  commit = "a08c6f8b9ded3cc4e99fc7ac6d951a60b578878d";
  hash = "sha256:1sf5l3c82l6x91v5qj1mcx6fqmvr5446bqmyf60kcvcpg7xgmr2s";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
