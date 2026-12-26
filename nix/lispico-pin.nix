rec {
  commit = "7254ae16ccddeed39f45b7d12fda8c2879537991";
  hash = "sha256:0z1r0ak1yqwis460g1zss8ka0nbd5nkv5922ghq7az1fiavyvx0i";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
