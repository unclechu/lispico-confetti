rec {
  commit = "3e60c186697ce9fdbd679de5deec6d0315fbe520";
  hash = "sha256:0l6hw3s6l51wjpd7my6s2pdshb5cmq5px88wdzwci8qg4rhnpf32";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
