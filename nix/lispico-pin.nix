rec {
  commit = "3bb810bb42fcc4e66d0198d533bcf78b8db1123b";
  hash = "sha256:0763vnpp5smpnqiiwciwwmzr7l3yjgajaf9qxv0v3a2kqvxw60mv";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
