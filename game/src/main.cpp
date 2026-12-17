#include "raylib.h"
#include "raymath.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"
#include <vector>
#include <iostream>

const unsigned int TARGET_FPS = 60;
float frame = 0;

Vector2 velocity, launchPosition;
float launchSpeed = 100.0f;
float launchAngle = 45.0f;
float groundAngle = 0.0f;

float launchPositionAdjustment = 50.0f;

Vector2	windowSize = { 1200, 800 };

//Week 3

//float gravity = 9.81f;

enum ColliderShape {
	CIRCLE,
	HALFPLANE
};

class Collider {
public:
	virtual ColliderShape GetShape() = 0;
	virtual void Draw() = 0;
	virtual ~Collider() = default;
};

class PhysicsBody : public Collider
{
public:
	Vector2 position;
	Vector2 velocity;
	float mass = 1.0f;
	float drag = 0.0f;
	float kFriction = 0.0f;
	float restitution = 1.0f; // bounciness! 1 = superball forever, 0 = wet pancake splat
	//float radius = 20.0f;
	Color initialColor = BLUE;
	float gravityScale = 1.0f;
	Color color = initialColor;

	Vector2 force = { 0, 0 };
	Vector2 gravityForce = { 0, 0 };
	Vector2 normalForce = { 0, 0 };
	Vector2 frictionForce = { 0, 0 };
};

class Circle : public PhysicsBody {
public:
	float radius;

	Circle(float r) {
		radius = r;
	}

	ColliderShape GetShape() override {
		return CIRCLE;
	}

	void Draw() override {
		DrawCircleV(position, radius, color);
		// scaled down so the arrows dont poke out of my monitor
		DrawLineEx(position, position + gravityForce * 0.25f, 3.0f, PURPLE);
		DrawLineEx(position, position + normalForce * 0.25f, 3.0f, GREEN);
		DrawLineEx(position, position + frictionForce * 0.25f, 3.0f, ORANGE);
		DrawLineEx(position, position + velocity * 0.5f, 3.0f, RED);
	}
};

class HalfPlane : public PhysicsBody {
public:
	Vector2 normal;

	HalfPlane(Vector2 n = { 0, -1 }) {
		normal = Vector2Normalize(n);
	}

	ColliderShape GetShape() override {
		return HALFPLANE;
	}

	void Draw() override {
		Vector2 tangent = { -normal.y, normal.x };
		float planeLength = 2000.0f;
		Vector2 planeStart = position + (tangent * -planeLength);
		Vector2 planeEnd = position + (tangent * planeLength);
		DrawLineEx(planeStart, planeEnd, 2.0f, color);

		float normalLength = 50.0f;
		Vector2 normalEnd = position + (normal * -normalLength);
		DrawLineEx(position, normalEnd, 2.0f, color);
		DrawCircleV(position, 3.0f, color);
	}
};

bool ResolveCollisionCircle(Circle* a, Circle* b) {
	Vector2 displacement = b->position - a->position;
	float distance = Vector2Length(displacement);

	float radA = a->radius;
	float radB = b->radius;
	float overlap = radA + radB - distance;
	if (overlap > 0.0f && distance > 0.0001f) {
		Vector2 normal = displacement / distance; 
		float invMassA = a->mass > 0.0f ? 1.0f / a->mass : 0.0f;
		float invMassB = b->mass > 0.0f ? 1.0f / b->mass : 0.0f;
		float invMassSum = invMassA + invMassB;

		if (invMassSum > 0.0f) {
			// POV of A: how fast is B coming at me?
			Vector2 relVel = b->velocity - a->velocity;
			float velAlongNormal = Vector2DotProduct(relVel, normal);
			// only bonk if they are actually moving TOWARD each other (< 0)
			if (velAlongNormal < 0.0f) {
				float e = fminf(a->restitution, b->restitution); // least bouncy ball wins
				// both balls get the SAME momentum kick j, just opposite directions!
				float j = -(1.0f + e) * velAlongNormal / invMassSum;
				Vector2 impulse = normal * j;
				a->velocity -= impulse * invMassA; // A gets pushed back (scaled by 1/mA)
				b->velocity += impulse * invMassB; // B gets pushed forward (scaled by 1/mB)

				// std::cout << "Bonk! j = " << j << " | dP_A = " << -j << " | dP_B = " << j << std::endl;
			}
		}

		// Position resolution (MTV) - split 50/50 so they stop hugging each other
		a->position -= normal * (overlap * 0.5f);
		b->position += normal * (overlap * 0.5f);
		return true;
	}
	return false;
}

bool isOverlappingCircleCircle(Circle* a, Circle* b) {
	Vector2 displacement = b->position - a->position;
	float distance = Vector2LengthSqr(displacement);
	float radA = a->radius;
	float radB = b->radius;
	float sumRadius = radA + radB;
	return distance < sumRadius * sumRadius;
}

bool isOverlappingCircleHalfPlane(Circle* circle, HalfPlane* halfplane) {
	Vector2 displacement = halfplane->position - circle->position;
	float dot = Vector2DotProduct(displacement, halfplane->normal);
	return dot < circle->radius;
}

bool resolveCollisionCircleHalfPlane(Circle* circle, HalfPlane* halfplane, float dt) {
	Vector2 displacement = halfplane->position - circle->position;
	float distance = Vector2DotProduct(displacement, halfplane->normal);
	float overlap = circle->radius - distance;
	if (overlap >= -0.05f) {
		Vector2 surfaceNormal = halfplane->normal * -1.0f; // flip it so it points UP out of the floor
		if (overlap > 0.0f) {
			circle->position += surfaceNormal * overlap; // shove ball out of the floor
		}
		float velIntoPlane = Vector2DotProduct(circle->velocity, surfaceNormal);
		if (velIntoPlane < 0.0f) {
			float e = fminf(circle->restitution, halfplane->restitution);
			// tiny speed cutoff so resting balls dont do annoying micro-jitter forever
			if (fabsf(velIntoPlane) < 2.5f) e = 0.0f;
			// floor has infinite mass so 100% of the bounce goes into the ball!
			circle->velocity -= surfaceNormal * ((1.0f + e) * velIntoPlane);
		}

		// only apply normal + friction forces if the ball is chillin on the floor, not launching upward
		float fgDotN = Vector2DotProduct(circle->gravityForce, surfaceNormal);
		if (fgDotN < 0.0f && Vector2DotProduct(circle->velocity, surfaceNormal) <= 1.0f) {
			float normalMag = -fgDotN;
			circle->normalForce = surfaceNormal * normalMag;

			Vector2 inPlaneForce = circle->gravityForce + circle->normalForce;
			float inPlaneForceMag = Vector2Length(inPlaneForce);

			float frictionMag = circle->kFriction * normalMag;

			Vector2 inPlaneVel = circle->velocity - surfaceNormal * Vector2DotProduct(circle->velocity, surfaceNormal);
			float speed = Vector2Length(inPlaneVel);

			if (speed > 0.01f) {
				circle->frictionForce = (inPlaneVel / speed) * -frictionMag;
				Vector2 nextVel = inPlaneVel + ((inPlaneForce + circle->frictionForce) / circle->mass) * dt;
				if (Vector2DotProduct(nextVel, inPlaneVel) <= 0.0f && frictionMag >= inPlaneForceMag) {
					circle->velocity -= inPlaneVel;
					circle->frictionForce = inPlaneForce * -1.0f;
				}
			}
			else if (inPlaneForceMag > 0.001f) {
				float clampedFriction = frictionMag > inPlaneForceMag ? inPlaneForceMag : frictionMag;
				circle->frictionForce = (inPlaneForce / inPlaneForceMag) * -clampedFriction;
			}
		}
		return true;
	}
	return false;
}

class Bounds2D
{
public:
	Vector2 min;
	Vector2 max;
	float margin = 50.0f;

	Bounds2D()
	{
		min = { -margin, -margin };
		max = { windowSize.x + margin, windowSize.y + margin };
	}

	bool isInside( Vector2& position)
	{
		return position.x >= min.x && position.x <= max.x &&
			position.y >= min.y && position.y <= max.y;
	}
};

class PhysicsWorld
{
public:
    Vector2 gravity = { 0, 100.0f };
    std::vector<PhysicsBody*> bodies;
    const float FIXED_DELTA_TIME = 1.0f / (float)TARGET_FPS;
	float frame = 0.0f, time;
	Bounds2D bounds;

	void addBody(PhysicsBody* body) {
		bodies.push_back(body);
	}

	void deleteBody(int index) {
		if (index >= 0 && index < bodies.size()) {
			bodies.erase(bodies.begin() + index);
		}
	}

	void Update() {
        frame += 1;
        time = frame * FIXED_DELTA_TIME;
		for (int i = 0; i < bodies.size(); i++)
		{
			bodies[i]->color = bodies[i]->initialColor;
			bodies[i]->gravityForce = gravity * bodies[i]->mass * bodies[i]->gravityScale;
			bodies[i]->normalForce = { 0, 0 };
			bodies[i]->frictionForce = { 0, 0 };
		}
		//Update Collisions
		for (int i = 0; i < bodies.size(); i++)
		{
			for (int j = i + 1; j < bodies.size(); j++)
			{
				PhysicsBody* bodyA = bodies[i];
				PhysicsBody* bodyB = bodies[j];
				ColliderShape shapeA = bodyA->GetShape();
				ColliderShape shapeB = bodyB->GetShape();
				bool collided = false;
				if (shapeA == CIRCLE && shapeB == CIRCLE)
				{
					collided = ResolveCollisionCircle(static_cast<Circle*>(bodyA), static_cast<Circle*>(bodyB));
				}
				else if (shapeA == CIRCLE && shapeB == HALFPLANE)
				{
					collided = resolveCollisionCircleHalfPlane(static_cast<Circle*>(bodyA), static_cast<HalfPlane*>(bodyB), FIXED_DELTA_TIME);
				}
				else if (shapeA == HALFPLANE && shapeB == CIRCLE)
				{
					collided = resolveCollisionCircleHalfPlane(static_cast<Circle*>(bodyB), static_cast<HalfPlane*>(bodyA), FIXED_DELTA_TIME);
				}
			}
		}
		//Update positions
		for (int i = 0; i < bodies.size(); i++)
		{
			bodies[i]->force = bodies[i]->gravityForce + bodies[i]->normalForce + bodies[i]->frictionForce;
			Vector2 acc = bodies[i]->force / bodies[i]->mass;
			bodies[i]->velocity += acc * FIXED_DELTA_TIME;
			bodies[i]->position += bodies[i]->velocity * FIXED_DELTA_TIME;

			bodies[i]->velocity *= 1.0f - bodies[i]->drag * FIXED_DELTA_TIME;

			if (i > 2 && !bounds.isInside(bodies[i]->position))
			{
				deleteBody(i);
			}
		}
	}

	void Draw() {
		for (int i = 0; i < bodies.size(); i++)
		{
			bodies[i]->Draw();
		}
	}

};

PhysicsWorld world;

int main()
{
    InitWindow(windowSize.x, windowSize.y, "Physics-Labs");
    SetTargetFPS(TARGET_FPS);
	launchPosition = { 100, 700 };

	/*PhysicsBody target = { { 1000, 700 }, { 0, 0 }, 1.0f, 0.0f, YELLOW, 0.0f };
	target.collider = new Circle(50.0f);
	world.bodies.push_back(target);
	{ 500, 500 }, { 0, 0 }, 1.0f, 0.0f, RED, 0.0f);
	*/

	HalfPlane* ground = new HalfPlane({ 0, 1 });
	ground->position = { 600, 550 };
	ground->initialColor = BLACK;
	ground->velocity = { 0, 0 };
	ground->mass = 1.0f;
	ground->drag = 0.0f;
	ground->gravityScale = 0.0f;

	Circle* sphere1 = new Circle(20.0f);
	sphere1->initialColor = RED;
	sphere1->kFriction = 0.0f;

	Circle* sphere2 = new Circle(20.0f);
	sphere2->initialColor = BLUE;
	sphere2->kFriction = 0.0f;

	int scenario = 1;
	float mass1 = 2.0f, mass2 = 2.0f;
	Vector2 initVel1 = { 0, 0 }, initVel2 = { 0, 0 };
	float restitution = 1.0f;

	auto restartScenario = [&]() {
		world.bodies.clear();
		groundAngle = 0.0f;
		ground->normal = { 0, 1 };
		ground->restitution = restitution;
		world.bodies.push_back(ground);

		sphere1->mass = mass1;
		sphere1->velocity = initVel1;
		sphere1->restitution = restitution;
		sphere2->mass = mass2;
		sphere2->velocity = initVel2;
		sphere2->restitution = restitution;

		if (scenario == 1) {
			// Scenario 1: Bouncy ball
			// TEST 1a: Restitution = 1.0 -> should bounce right back up to y = 250 forever
			// TEST 1b: Restitution = 0.6 -> each bounce gets smaller until it chills on the floor
			// TEST 1c: Restitution = 0.0 -> dead splat, zero bounce
			sphere1->radius = 20.0f;
			sphere1->position = { 600, 250 };
			world.bodies.push_back(sphere1);
		}
		else if (scenario == 2) {
			// Scenario 2: Pool Table Collision
			// TEST 2a (Equal mass): m1 = 2, m2 = 2, v1x = 180, v2x = 0 -> Red stops dead (v=0), Blue steals all speed (v=180)
			// TEST 2b (Heavy hits light): m1 = 8, m2 = 2 -> Red slows to 90, Blue blasts off at 240 (check p: both changed by 480!)
			// TEST 2c (Light hits heavy): m1 = 2, m2 = 8 -> Red bounces backwards (-90), Blue barely budges (60) (both dP = 480!)
			// TEST 2d (Inelastic): Restitution = 0.0, m1 = 2, m2 = 2 -> both stick together moving at half speed (90)
			sphere1->radius = 20.0f;
			sphere2->radius = 20.0f;
			sphere1->position = { 350, ground->position.y - sphere1->radius };
			sphere2->position = { 650, ground->position.y - sphere2->radius };
			world.bodies.push_back(sphere1);
			world.bodies.push_back(sphere2);
		}
		else if (scenario == 3) {
			// Scenario 3: Galilean Cannon (big chonky ball on bottom, smol ball on top)
			// tiny 3px gap so big ball hits the floor FIRST, bounces UP, then uppercuts smol ball to the moon
			// TEST 3a: m1 = 8, m2 = 2 -> Blue launches way higher than where it started!
			// TEST 3b: m1 = 20, m2 = 0.5 -> Blue enters low Earth orbit (goodbye little buddy)
			// TEST 3c: m1 = 2, m2 = 2 -> equal mass, much less dramatic bounce
			sphere1->radius = 30.0f;
			sphere2->radius = 15.0f;
			sphere1->position = { 600, 320 };
			sphere2->position = { 600, 320 - sphere1->radius - sphere2->radius - 3.0f };
			world.bodies.push_back(sphere1);
			world.bodies.push_back(sphere2);
		}
	};

	restartScenario();

    while (!WindowShouldClose())
    {
        BeginDrawing();

        ClearBackground(SKYBLUE);

        GuiSlider(Rectangle{ 100, 5, 220, 20 }, "Gravity", TextFormat("%.1f", world.gravity.y), &world.gravity.y, -50.0f, 200.0f);
        GuiSlider(Rectangle{ 100, 30, 220, 20 }, "Ground Angle", TextFormat("%.1f", groundAngle), &groundAngle, -60.0f, 60.0f);
        GuiSlider(Rectangle{ 100, 55, 220, 20 }, "Restitution", TextFormat("%.2f", restitution), &restitution, 0.0f, 1.0f);

        GuiSlider(Rectangle{ 520, 5, 180, 20 }, "Ball 1 Mass", TextFormat("%.1f", mass1), &mass1, 0.5f, 20.0f);
        GuiSlider(Rectangle{ 520, 30, 180, 20 }, "Ball 1 Vel X", TextFormat("%.0f", initVel1.x), &initVel1.x, -300.0f, 300.0f);
        GuiSlider(Rectangle{ 520, 55, 180, 20 }, "Ball 1 Vel Y", TextFormat("%.0f", initVel1.y), &initVel1.y, -300.0f, 300.0f);

        GuiSlider(Rectangle{ 880, 5, 180, 20 }, "Ball 2 Mass", TextFormat("%.1f", mass2), &mass2, 0.5f, 20.0f);
        GuiSlider(Rectangle{ 880, 30, 180, 20 }, "Ball 2 Vel X", TextFormat("%.0f", initVel2.x), &initVel2.x, -300.0f, 300.0f);
        GuiSlider(Rectangle{ 880, 55, 180, 20 }, "Ball 2 Vel Y", TextFormat("%.0f", initVel2.y), &initVel2.y, -300.0f, 300.0f);

        if (GuiButton(Rectangle{ 20, 85, 120, 25 }, "1: Bouncy Ball")) {
            scenario = 1; mass1 = 2.0f; initVel1 = { 0, 0 };
            restartScenario();
        }
        if (GuiButton(Rectangle{ 145, 85, 120, 25 }, "2: Pool Table")) {
            scenario = 2; mass1 = 2.0f; mass2 = 2.0f; initVel1 = { 180, 0 }; initVel2 = { 0, 0 };
            restartScenario();
        }
        if (GuiButton(Rectangle{ 270, 85, 130, 25 }, "3: Galilean")) {
            scenario = 3; mass1 = 8.0f; mass2 = 2.0f; initVel1 = { 0, 0 }; initVel2 = { 0, 0 };
            restartScenario();
        }
        if (GuiButton(Rectangle{ 405, 85, 100, 25 }, "Restart (R)") || IsKeyPressed(KEY_R)) {
            restartScenario();
        }

        sphere1->mass = mass1;
        sphere2->mass = mass2;
        sphere1->restitution = sphere2->restitution = ground->restitution = restitution;
        ground->normal = Vector2Rotate({ 0, 1 }, groundAngle * DEG2RAD);

        if (IsKeyDown(KEY_UP)) {
			launchPosition.y -= launchPositionAdjustment * GetFrameTime();
        }
        if (IsKeyDown(KEY_DOWN)) {
            launchPosition.y += launchPositionAdjustment * GetFrameTime();
        }

        velocity = { launchSpeed * cosf(launchAngle * DEG2RAD), launchSpeed * -sinf(launchAngle * DEG2RAD) };
		DrawCircleV(launchPosition, 20, RED);
        DrawLineEx(launchPosition, launchPosition + velocity, 2, RED);

        DrawText(TextFormat("Ball 1 (Red): v=(%.1f, %.1f)  p=(%.1f, %.1f)", sphere1->velocity.x, sphere1->velocity.y, sphere1->mass * sphere1->velocity.x, sphere1->mass * sphere1->velocity.y), 20, 120, 18, RED);
        if (scenario != 1) {
            DrawText(TextFormat("Ball 2 (Blue): v=(%.1f, %.1f)  p=(%.1f, %.1f)", sphere2->velocity.x, sphere2->velocity.y, sphere2->mass * sphere2->velocity.x, sphere2->mass * sphere2->velocity.y), 20, 142, 18, BLUE);
        }
        DrawRectangle(0, 750, 1200, 50, GREEN);
        DrawText("Game Physics - Alvaro Rolon 101538323!", 10, 760, 25, RED);

			
        if (IsKeyPressed(KEY_SPACE))
        {
			Color bodyColor = { GetRandomValue(0, 255), GetRandomValue(0, 255), GetRandomValue(0, 255), 255 };
			float radius = GetRandomValue(10, 50);
			Circle* newCircle = new Circle(radius);
			newCircle->position = launchPosition;
			newCircle->velocity = velocity;
			newCircle->initialColor = bodyColor;
			world.bodies.push_back(newCircle);
        }
        world.Update();
        world.Draw();

        EndDrawing();
    }

    CloseWindow();
    return 0;
}
