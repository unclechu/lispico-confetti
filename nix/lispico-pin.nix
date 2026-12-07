rec {
  commit = "d9b9e301201ccb4a1c07195bf1009af6abd694bb";
  hash = "sha256:0jlw9kl5q98njb9xpqcpfjz6nx221s14bddlnbmggw2w4yf5v614";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
