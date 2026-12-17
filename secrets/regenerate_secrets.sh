gpg --list-secret-keys
SEC="34F3913052EE4F5039B14A82F0AE6963F52751B5"
gpg --yes -r $SEC -o ./lhotakj.development.gpg -e ../.secrets.lhotakj.development