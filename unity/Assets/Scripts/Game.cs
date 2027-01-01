using System.Collections.Generic;
using UnityEngine;

// Khaali scene me Play dabao: poora game code se banta hai
public class Game : MonoBehaviour
{
    class Bot { public Transform t; public int hp = 100; public float cool; }

    Transform player;
    Camera cam;
    readonly List<Bot> bots = new List<Bot>();
    int hp = 100, ammo = 30;
    float yaw, cool, reload;

    [RuntimeInitializeOnLoadMethod]
    static void Boot() { new GameObject("Game").AddComponent<Game>(); }

    static Transform Make(PrimitiveType type, Vector3 pos, Vector3 scale, Color color)
    {
        var o = GameObject.CreatePrimitive(type);
        o.transform.position = pos;
        o.transform.localScale = scale;
        o.GetComponent<Renderer>().material.color = color;
        return o.transform;
    }

    void Start()
    {
        Make(PrimitiveType.Cube, new Vector3(0, -0.5f, 0), new Vector3(120, 1, 120), new Color(0.25f, 0.33f, 0.18f));
        for (int i = 0; i < 12; i++)
            Make(PrimitiveType.Cube, Spot(), new Vector3(7, 7, 6), new Color(0.55f, 0.3f, 0.22f));
        for (int i = 0; i < 40; i++)
        {
            var p = Spot();
            Make(PrimitiveType.Cylinder, p + Vector3.up * 1.5f, new Vector3(0.5f, 1.5f, 0.5f), new Color(0.3f, 0.2f, 0.1f));
            Make(PrimitiveType.Sphere, p + Vector3.up * 3.8f, Vector3.one * 2.8f, new Color(0.13f, 0.3f, 0.1f));
        }
        player = Make(PrimitiveType.Capsule, Vector3.up, Vector3.one, new Color(0.2f, 0.3f, 0.15f));
        Destroy(player.GetComponent<Collider>());
        player.gameObject.AddComponent<CharacterController>();
        for (int i = 0; i < 10; i++)
            bots.Add(new Bot { t = Make(PrimitiveType.Capsule, Spot() + Vector3.up, Vector3.one, new Color(0.6f, 0.15f, 0.12f)) });
        cam = Camera.main != null ? Camera.main : new GameObject("Cam").AddComponent<Camera>();
        if (FindObjectsByType<Light>(FindObjectsSortMode.None).Length == 0)
        {
            var sun = new GameObject("Sun").AddComponent<Light>();
            sun.type = LightType.Directional;
            sun.transform.rotation = Quaternion.Euler(45, 30, 0);
        }
        QualitySettings.shadows = ShadowQuality.All;
    }

    static Vector3 Spot()
    {
        Vector3 p;
        do p = new Vector3(Random.Range(-55f, 55f), 0, Random.Range(-55f, 55f));
        while (p.magnitude < 14);
        return p;
    }

    void Update()
    {
        if (hp <= 0) return;
        float dt = Time.deltaTime, turn = Input.GetAxis("Horizontal"), move = Input.GetAxis("Vertical");
        bool fire = Input.GetKey(KeyCode.Space);
        foreach (var t in Input.touches)
        {
            // baayin taraf chalna aur ghumna, dayin taraf goli
            if (t.position.x > Screen.width * 0.6f) { fire = true; continue; }
            var d = (t.position - new Vector2(Screen.width * 0.18f, Screen.height * 0.28f)) / (Screen.height * 0.15f);
            turn = Mathf.Clamp(d.x, -1, 1);
            move = Mathf.Clamp(d.y, -1, 1);
        }
        yaw += turn * 120 * dt;
        player.rotation = Quaternion.Euler(0, yaw, 0);
        player.GetComponent<CharacterController>().SimpleMove(player.forward * move * 7);

        cool -= dt;
        if (ammo == 0) { reload += dt; if (reload > 1.5f) { ammo = 30; reload = 0; } }
        if (fire && cool <= 0 && ammo > 0) Shoot();

        foreach (var b in bots)
        {
            var to = player.position - b.t.position;
            b.cool -= dt;
            if (to.magnitude > 25) continue;
            if (to.magnitude > 10) b.t.position += new Vector3(to.x, 0, to.z).normalized * 3 * dt;
            if (b.cool <= 0 && Physics.Raycast(b.t.position + to.normalized, to, out var h) && h.transform == player)
            {
                b.cool = 1.2f;
                hp -= 7;
            }
        }
        cam.transform.position = player.position - player.forward * 6 + Vector3.up * 3;
        cam.transform.LookAt(player.position + player.forward * 6);
    }

    void Shoot()
    {
        cool = 0.15f;
        ammo--;
        // aim lock: saamne 15 degree ke andar sabse paas wala dushman
        var dir = player.forward;
        float best = 40;
        foreach (var b in bots)
        {
            var to = b.t.position - player.position;
            if (to.magnitude < best && Vector3.Angle(player.forward, to) < 15) { best = to.magnitude; dir = to.normalized; }
        }
        if (!Physics.Raycast(player.position + dir, dir, out var hit, 60)) return;
        var bot = bots.Find(b => b.t == hit.transform);
        if (bot == null) return;
        bool head = hit.point.y > bot.t.position.y + 0.55f;
        bot.hp -= head ? 50 : 25;
        if (bot.hp <= 0) { Destroy(bot.t.gameObject); bots.Remove(bot); }
    }

    void OnGUI()
    {
        GUI.skin.label.fontSize = Screen.height / 20;
        var text = hp <= 0 ? "Aap haar gaye" : bots.Count == 0 ? "Aap jeet gaye!" : $"HP {hp}   AMMO {ammo}   DUSHMAN {bots.Count}";
        GUI.Label(new Rect(30, 20, Screen.width, Screen.height / 10f), text);
    }
}
