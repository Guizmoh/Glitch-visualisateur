# Mes courses — appli Android

Une petite appli Android qui embarque la page web de `courses/` (index.html et
partage.html). Elle fonctionne hors connexion dès l'installation, et branche le
partage et le presse-papiers sur ceux d'Android.

La page garde l'adresse du site (`https://guizmoh.github.io/Glitch-visualisateur/courses/`)
même si ses fichiers viennent de l'APK : les liens partagés pointent donc vers le site.

## Construire l'APK

```sh
ANDROID_HOME=/chemin/vers/android-sdk ./construire-apk.sh
```

Il faut Java et, dans le SDK Android, `platforms;android-34` et `build-tools;35.0.0`.
Le résultat est `courses/mes-courses.apk`, téléchargeable sur le site.

Après une modification de la page web, il faut reconstruire l'APK pour que l'appli
en profite. Le numéro de version suit le nombre de commits, pour que chaque nouvelle
APK s'installe par-dessus l'ancienne sans perdre la liste.

`mes-courses.keystore` est la clé de signature de l'appli : la même doit servir à
chaque fois, sinon Android refuse la mise à jour. Ce n'est pas un secret important
(appli perso installée à la main), d'où sa présence ici.
