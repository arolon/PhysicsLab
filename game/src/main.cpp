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
		DrawLineEx(position, position + gravityForce * 2.0f, 3.0f, PURPLE);
		DrawLineEx(position, position + normalForce * 2.0f, 3.0f, GREEN);
		DrawLineEx(position, position + frictionForce * 2.0f, 3.0f, ORANGE);
		DrawLineEx(position, position + velocity * 2.0f, 3.0f, RED);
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
	if (overlap > 0) {
		float mtv = Vector2LengthSqr(displacement) / distance * overlap;
		a->velocity -= displacement * (mtv / distance);
		b->velocity += displacement * (mtv / distance);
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
		Vector2 surfaceNormal = halfplane->normal * -1.0f;
		if (overlap > 0.0f) {
			circle->position += surfaceNormal * overlap;
		}
		float velIntoPlane = Vector2DotProduct(circle->velocity, surfaceNormal);
		if (velIntoPlane < 0.0f) {
			circle->velocity -= surfaceNormal * velIntoPlane;
		}

		float fgDotN = Vector2DotProduct(circle->gravityForce, surfaceNormal);
		if (fgDotN < 0.0f) {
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
    Vector2 gravity = { 0, 9.81f };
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

			if (i > 4 && !bounds.isInside(bodies[i]->position))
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
	ground->position = { 600, 500 };
	ground->initialColor = BLACK;
	ground->velocity = { 0, 0 };
	ground->mass = 1.0f;
	ground->drag = 0.0f;
	ground->gravityScale = 0.0f;

	world.bodies.push_back(ground);

	Circle* greenSphere = new Circle(20.0f);
	greenSphere->position = { 300, 480 };
	greenSphere->velocity = { 0, 0 };
	greenSphere->mass = 2.0f;
	greenSphere->kFriction = 0.8f;
	greenSphere->initialColor = GREEN;

	Circle* yellowSphere = new Circle(20.0f);
	yellowSphere->position = { 480, 480 };
	yellowSphere->velocity = { 0, 0 };
	yellowSphere->mass = 8.0f;
	yellowSphere->kFriction = 0.8f;
	yellowSphere->initialColor = YELLOW;

	Circle* redSphere = new Circle(20.0f);
	redSphere->position = { 680, 480 };
	redSphere->velocity = { 0, 0 };
	redSphere->mass = 2.0f;
	redSphere->kFriction = 0.1f;
	redSphere->initialColor = RED;

	Circle* blueSphere = new Circle(20.0f);
	blueSphere->position = { 860, 480 };
	blueSphere->velocity = { 0, 0 };
	blueSphere->mass = 8.0f;
	blueSphere->kFriction = 0.1f;
	blueSphere->initialColor = BLUE;

	world.bodies.push_back(greenSphere);
	world.bodies.push_back(yellowSphere);
	world.bodies.push_back(redSphere);
	world.bodies.push_back(blueSphere);

    while (!WindowShouldClose())
    {
        BeginDrawing();

        ClearBackground(SKYBLUE);

        GuiSlider(Rectangle{100,5,250,20}, "Launch Speed", TextFormat("%.2f", launchSpeed), &launchSpeed, 1, 200);
        GuiSlider(Rectangle{100,30,250,20}, "Launch Angle", TextFormat("%.2f", launchAngle), &launchAngle, -90, 90);
        GuiSlider(Rectangle{ 100,60,250,20 }, "Gravity", TextFormat("%.2f", world.gravity.y), &world.gravity.y, -20.0f, 20.0f);
        GuiSlider(Rectangle{ 100,90,250,20 }, "Gravity in X", TextFormat("%.2f", world.gravity.x), &world.gravity.x, -20.0f, 20.0f);
        GuiSlider(Rectangle{ 100,120,250,20 }, "Ground Angle", TextFormat("%.1f", groundAngle), &groundAngle, -60.0f, 60.0f);

        GuiSlider(Rectangle{ 500,5,180,20 }, "Red Mass", TextFormat("%.1f", redSphere->mass), &redSphere->mass, 0.5f, 20.0f);
        GuiSlider(Rectangle{ 500,30,180,20 }, "Green Mass", TextFormat("%.1f", greenSphere->mass), &greenSphere->mass, 0.5f, 20.0f);
        GuiSlider(Rectangle{ 500,55,180,20 }, "Blue Mass", TextFormat("%.1f", blueSphere->mass), &blueSphere->mass, 0.5f, 20.0f);
        GuiSlider(Rectangle{ 500,80,180,20 }, "Yellow Mass", TextFormat("%.1f", yellowSphere->mass), &yellowSphere->mass, 0.5f, 20.0f);

        GuiSlider(Rectangle{ 860,5,180,20 }, "Red kFriction", TextFormat("%.2f", redSphere->kFriction), &redSphere->kFriction, 0.0f, 2.0f);
        GuiSlider(Rectangle{ 860,30,180,20 }, "Green kFriction", TextFormat("%.2f", greenSphere->kFriction), &greenSphere->kFriction, 0.0f, 2.0f);
        GuiSlider(Rectangle{ 860,55,180,20 }, "Blue kFriction", TextFormat("%.2f", blueSphere->kFriction), &blueSphere->kFriction, 0.0f, 2.0f);
        GuiSlider(Rectangle{ 860,80,180,20 }, "Yellow kFriction", TextFormat("%.2f", yellowSphere->kFriction), &yellowSphere->kFriction, 0.0f, 2.0f);

        ground->normal = Vector2Rotate({ 0, 1 }, groundAngle * DEG2RAD);

        if (IsKeyPressed(KEY_R)) {
            Vector2 surfaceNormal = ground->normal * -1.0f;
            Vector2 tangent = { ground->normal.y, -ground->normal.x };
            greenSphere->position = ground->position + tangent * -300.0f + surfaceNormal * greenSphere->radius;
            yellowSphere->position = ground->position + tangent * -120.0f + surfaceNormal * yellowSphere->radius;
            redSphere->position = ground->position + tangent * 80.0f + surfaceNormal * redSphere->radius;
            blueSphere->position = ground->position + tangent * 260.0f + surfaceNormal * blueSphere->radius;
            greenSphere->velocity = yellowSphere->velocity = redSphere->velocity = blueSphere->velocity = { 0, 0 };
        }

        if (IsKeyDown(KEY_UP)) {
			launchPosition.y -= launchPositionAdjustment * GetFrameTime();
        }
        if (IsKeyDown(KEY_DOWN)) {
            launchPosition.y += launchPositionAdjustment * GetFrameTime();
        }

        velocity = { launchSpeed * cosf(launchAngle * DEG2RAD), launchSpeed * -sinf(launchAngle * DEG2RAD) };
		DrawCircleV(launchPosition, 20, RED);
        DrawLineEx(launchPosition, launchPosition + velocity, 2, RED);

        DrawText("Press R to Reset Spheres", 500, 115, 20, BLACK);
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
