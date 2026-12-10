# récupère les 100 dernières photographies, le dernier niveau de batterie et permet de consulter chaque JPEG directement depuis MariaDB
import os
from datetime import datetime

import mysql.connector
from flask import Flask, render_template, Response, abort

app = Flask(__name__)


def connexion_db():
    return mysql.connector.connect(
        host=os.getenv("MYSQL_HOST", "mariadb"),
        user=os.getenv("MYSQL_USER", "espuser"),
        password=os.environ["MYSQL_PASSWORD"],
        database=os.getenv("MYSQL_DATABASE", "esp32")
    )


@app.route("/")
def accueil():
    db = connexion_db()
    cursor = db.cursor(dictionary=True)

    cursor.execute("""
        SELECT id, photo_id, image_size, mqtt_timestamp
        FROM images
        ORDER BY id DESC
        LIMIT 100
    """)
    photos = cursor.fetchall()

    cursor.execute("""
        SELECT niveau, mqtt_timestamp
        FROM batteries
        ORDER BY id DESC
        LIMIT 1
    """)
    batterie = cursor.fetchone()

    cursor.close()
    db.close()

    return render_template(
        "index.html",
        photos=photos,
        batterie=batterie
    )


@app.route("/image/<int:image_id>")
def afficher_image(image_id):
    db = connexion_db()
    cursor = db.cursor()

    cursor.execute(
        "SELECT image_data FROM images WHERE id = %s",
        (image_id,)
    )
    resultat = cursor.fetchone()

    cursor.close()
    db.close()

    if resultat is None:
        abort(404)

    return Response(resultat[0], mimetype="image/jpeg")


@app.route("/health")
def health():
    return {"status": "ok"}


if __name__ == "__main__":
    app.run(host="0.0.0.0", port=5000)
